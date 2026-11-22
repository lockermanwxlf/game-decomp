// Headless Ghidra post-script: decompile every function and write one JSON object per line.
//
//   analyzeHeadless <projdir> <projname> -import <binary> \
//       -scriptPath ghidra_scripts -postScript ExportDecompiled.java <out.jsonl> [timeout] [seeds.txt] \
//       -deleteProject
//
// seeds.txt (optional): function start offsets, one per line, from gamedecomp.eh_frame.
//
// Each record: {"name", "entry", "offset", "size", "c", "error"}
//   offset = entry - imageBase. This matches gamedecomp.dwarf_funcs offsets
//   (DWARF low_pc - ELF load base), so records join on offset for PIE and non-PIE.
//
// STATUS: verified on Ghidra 12.2 (Chocolate Doom gcc -O0/-O2, 2026-11-22).
//@category Export

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;

import ghidra.program.model.address.Address;

import java.io.BufferedWriter;
import java.io.FileWriter;
import java.nio.file.Files;
import java.nio.file.Path;

public class ExportDecompiled extends GhidraScript {

    private static String esc(String s) {
        if (s == null) return "null";
        StringBuilder b = new StringBuilder("\"");
        for (char c : s.toCharArray()) {
            switch (c) {
                case '"': b.append("\\\""); break;
                case '\\': b.append("\\\\"); break;
                case '\n': b.append("\\n"); break;
                case '\r': b.append("\\r"); break;
                case '\t': b.append("\\t"); break;
                default:
                    if (c < 0x20) b.append(String.format("\\u%04x", (int) c));
                    else b.append(c);
            }
        }
        return b.append('"').toString();
    }

    // Create a function at every listed offset Ghidra's analysis missed.
    // Offsets come from .eh_frame (gamedecomp.eh_frame); stripped binaries hide
    // functions that are only reached through pointers.
    private void seedFunctions(String path) throws Exception {
        Address base = currentProgram.getImageBase();
        int seeds = 0, created = 0, failed = 0;
        for (String line : Files.readAllLines(Path.of(path))) {
            if (line.isBlank()) continue;
            seeds++;
            Address a = base.add(Long.parseLong(line.trim()));
            if (getFunctionAt(a) != null) continue;
            disassemble(a);
            if (createFunction(a, null) != null) created++;
            else failed++;
        }
        println("ExportDecompiled: " + seeds + " seeds, created " + created + " functions, " + failed + " failed");
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            printerr("usage: ExportDecompiled.java <out.jsonl> [timeoutSeconds]");
            return;
        }
        int timeout = args.length > 1 ? Integer.parseInt(args[1]) : 60;
        if (args.length > 2) seedFunctions(args[2]);

        DecompInterface ifc = new DecompInterface();
        ifc.setOptions(new DecompileOptions());
        ifc.toggleCCode(true);
        ifc.toggleSyntaxTree(false);
        ifc.openProgram(currentProgram);

        long base = currentProgram.getImageBase().getOffset();
        int n = 0, failed = 0;
        try (BufferedWriter w = new BufferedWriter(new FileWriter(args[0]))) {
            FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
            while (it.hasNext() && !monitor.isCancelled()) {
                Function f = it.next();
                // Skip imports and PLT stubs. Keep thunks to internal code: at -O2 a
                // source function that only tail-calls another becomes `endbr64; jmp X`.
                if (f.isExternal()) continue;
                if (f.isThunk()) {
                    Function target = f.getThunkedFunction(true);
                    if (target == null || target.isExternal()) continue;
                }
                DecompileResults r = ifc.decompileFunction(f, timeout, monitor);
                String c = null, err = null;
                if (r != null && r.decompileCompleted() && r.getDecompiledFunction() != null) {
                    c = r.getDecompiledFunction().getC();
                } else {
                    err = r == null ? "null result" : r.getErrorMessage();
                    failed++;
                }
                long entry = f.getEntryPoint().getOffset();
                w.write("{\"name\":" + esc(f.getName())
                        + ",\"entry\":" + entry
                        + ",\"offset\":" + (entry - base)
                        + ",\"size\":" + f.getBody().getNumAddresses()
                        + ",\"c\":" + esc(c)
                        + ",\"error\":" + esc(err) + "}\n");
                n++;
            }
        } finally {
            ifc.dispose();
        }
        println("ExportDecompiled: wrote " + n + " functions (" + failed + " failed) to " + args[0]);
    }
}
