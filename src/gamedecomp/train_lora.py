"""Train a LoRA adapter on prompt -> source pairs (configs/lora.yaml, same for every adapter).

Each example is prompt + target + EOS, exactly what the model sees at test
time followed by the answer. Loss is computed on the target and EOS only (prompt
labels are -100). Adapter checkpoints every `save_steps`; rerunning the same
command resumes from the newest one.

  python -m gamedecomp.train_lora --model models/llm4decompile-9b-v2 \
      --train data/pairs/train.jsonl --val data/pairs/val.jsonl --out runs/lora/game-9b-v2
  (--max-steps N for a smoke test)
"""
from __future__ import annotations

import argparse
import json
import math
import random
from pathlib import Path

import torch
import yaml

from gamedecomp.join import load


def encode(tok, prompt: str, target: str, max_tokens: int) -> dict | None:
    p = tok(prompt).input_ids                                   # as vLLM tokenizes it (this tokenizer adds no BOS)
    t = tok(target, add_special_tokens=False).input_ids + [tok.eos_token_id]
    if len(p) + len(t) > max_tokens:
        return None
    return {"input_ids": p + t, "labels": [-100] * len(p) + t}


class Collator:
    def __init__(self, pad_id: int):
        self.pad_id = pad_id

    def __call__(self, batch):
        n = max(len(b["input_ids"]) for b in batch)
        ids = torch.full((len(batch), n), self.pad_id)
        labels = torch.full((len(batch), n), -100)
        mask = torch.zeros((len(batch), n), dtype=torch.long)
        for i, b in enumerate(batch):
            k = len(b["input_ids"])
            ids[i, :k] = torch.tensor(b["input_ids"])
            labels[i, :k] = torch.tensor(b["labels"])
            mask[i, :k] = 1
        return {"input_ids": ids, "labels": labels, "attention_mask": mask}


def main(argv=None):
    from peft import LoraConfig, get_peft_model
    from transformers import AutoModelForCausalLM, AutoTokenizer, Trainer, TrainingArguments

    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--model", required=True)
    ap.add_argument("--train", required=True)
    ap.add_argument("--val", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--config", default="configs/lora.yaml")
    ap.add_argument("--max-steps", type=int, default=-1)
    a = ap.parse_args(argv)
    cfg = yaml.safe_load(open(a.config))
    lc, tc = cfg["lora"], cfg["train"]

    tok = AutoTokenizer.from_pretrained(a.model)
    pad = tok.pad_token_id if tok.pad_token_id is not None else tok.eos_token_id
    train = [e for r in load(a.train) if (e := encode(tok, r["prompt"], r["target_source"], tc["max_tokens"]))]
    val_rows = load(a.val)
    random.Random(tc["seed"]).shuffle(val_rows)
    val = [e for r in val_rows[:tc["eval_pairs"]]
           if (e := encode(tok, r["prompt"], r["target_source"], tc["max_tokens"]))]
    print(f"train examples {len(train)}, val examples {len(val)}, "
          f"train tokens {sum(len(e['input_ids']) for e in train)}", flush=True)

    model = AutoModelForCausalLM.from_pretrained(a.model, dtype=torch.bfloat16, attn_implementation="sdpa",
                                                 device_map={"": 0})
    model.config.use_cache = False
    model.gradient_checkpointing_enable(gradient_checkpointing_kwargs={"use_reentrant": False})
    model.enable_input_require_grads()
    model = get_peft_model(model, LoraConfig(r=lc["r"], lora_alpha=lc["alpha"], lora_dropout=lc["dropout"],
                                             target_modules=lc["target_modules"], task_type="CAUSAL_LM"))
    model.print_trainable_parameters()

    steps_per_epoch = math.ceil(len(train) / (tc["per_device_batch"] * tc["grad_accumulation"]))
    total = a.max_steps if a.max_steps > 0 else steps_per_epoch * tc["epochs"]
    args = TrainingArguments(
        output_dir=a.out, num_train_epochs=tc["epochs"], max_steps=a.max_steps,
        per_device_train_batch_size=tc["per_device_batch"], per_device_eval_batch_size=1,
        gradient_accumulation_steps=tc["grad_accumulation"], learning_rate=tc["learning_rate"],
        lr_scheduler_type=tc["scheduler"], warmup_steps=max(1, int(total * tc["warmup_fraction"])),
        weight_decay=tc["weight_decay"], bf16=True, seed=tc["seed"], data_seed=tc["seed"],
        logging_steps=tc["logging_steps"], save_steps=tc["save_steps"], save_total_limit=3,
        eval_strategy="steps", eval_steps=tc["eval_steps"], report_to="none",
        gradient_checkpointing=False,          # already enabled on the model above
        remove_unused_columns=False, dataloader_num_workers=2)
    trainer = Trainer(model=model, args=args, train_dataset=train, eval_dataset=val,
                      data_collator=Collator(pad))
    resume = any(Path(a.out).glob("checkpoint-*"))
    trainer.train(resume_from_checkpoint=resume or None)
    final = Path(a.out) / "final"
    model.save_pretrained(final)
    tok.save_pretrained(final)
    metrics = trainer.evaluate()
    (Path(a.out) / "final_metrics.json").write_text(json.dumps(metrics, indent=1))
    print(json.dumps(metrics), flush=True)


if __name__ == "__main__":
    main()
