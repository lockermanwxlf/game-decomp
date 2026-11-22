// Headless Ghidra post-script: decompile every function and write one JSON object per line.
//
//   analyzeHeadless <projdir> <projname> -import <binary> \
//       -scriptPath ghidra_scripts -postScript ExportDecompiled.java <out.jsonl> \
//       -deleteProject
//
// Each record: {"name", "entry", "offset", "size", "c", "error"}
//   offset = entry - imageBase. This matches gamedecomp.dwarf_funcs offsets
//   (DWARF low_pc - ELF load base), so records join on offset for PIE and non-PIE.
//
// STATUS: written for Ghidra 12.x, NOT yet run. Verify on one binary first.
//@category Export

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;

import java.io.BufferedWriter;
import java.io.FileWriter;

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

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            printerr("usage: ExportDecompiled.java <out.jsonl> [timeoutSeconds]");
            return;
        }
        int timeout = args.length > 1 ? Integer.parseInt(args[1]) : 60;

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
                if (f.isExternal() || f.isThunk()) continue;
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
