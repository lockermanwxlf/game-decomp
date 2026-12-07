# Final report spec (CSCI 4845/5845, Fall 2026) — copied from Canvas 2026-12-06

Due Fri Dec 11, 11:59 PM (America/Chicago), 15% of course grade, no late days. PDF on Canvas.
Format: ACL two-column (acl LaTeX/Overleaf template or ACL Word template). Solo: 4–6 pages of content,
unlimited references, same required sections.

Required sections:
- Abstract (~150 words): question/task, approach, headline result.
- Introduction: problem, why it matters, contributions as an explicit list ("We show that…").
- Related work: at least a handful of relevant papers/systems; what has been done, what the project adds
  (research track: load-bearing).
- Method: precise enough for a classmate to re-implement; model names/sizes, hyperparameters that matter,
  prompts verbatim (appendix fine for long prompts).
- Experimental setup: data (source, size, splits), baselines, metrics, how the test set and its labels were made.
- Results: main comparison as table/figure, honest prose. Every claim must trace to a number here.
- Analysis: error analysis with real examples; where the method fails and why; anything surprising
  ("the section I read most closely").
- Limitations: what the results do not show — scope, data, evaluation limits.
- Contribution statement: teams of 2+ only (not needed solo).
- AI-use disclosure: which tools, for what. Must be able to explain every claim.

Rubric (15): problem & related work 3 · methods correctness & clarity 4 · experiments + evaluation rigor 4 ·
analysis & limitations 3 · writing quality 1. Negative results honestly analyzed grade like positive ones;
what costs points: claims without numbers, comparisons without baselines, untrustworthy eval sets.

Advice: write the results table first; reproducibility via repo link footnote, data pointers, seeds.
