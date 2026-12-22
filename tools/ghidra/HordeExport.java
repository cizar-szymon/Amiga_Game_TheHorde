// Decompiles every function of the AmiHorde Ghidra program into one text file per 64 KB
// of address space under extracted/ghidra/decomp/ (never into the repository).
// Sets __watcall on functions that have no convention yet (made by auto analysis).
// @category AmiHorde

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;

import java.io.File;
import java.io.FileWriter;
import java.io.PrintWriter;
import java.util.HashMap;
import java.util.Map;

public class HordeExport extends GhidraScript {
    @Override
    public void run() throws Exception {
        String root = getScriptArgs().length > 0 ? getScriptArgs()[0] : ".";
        File dir = new File(root + "/extracted/ghidra/decomp");
        dir.mkdirs();

        FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
        for (Function f : it) {
            String cc = f.getCallingConventionName();
            if (cc == null || cc.equals("unknown") || cc.equals("default") || cc.equals("__stdcall")
                    || cc.equals("__cdecl")) {
                if (f.getEntryPoint().getOffset() < 0x50000) f.setCallingConvention("__watcall");
            }
        }

        DecompInterface di = new DecompInterface();
        di.openProgram(currentProgram);
        Map<Long, PrintWriter> out = new HashMap<>();
        int n = 0, bad = 0;
        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
            if (monitor.isCancelled()) break;
            long a = f.getEntryPoint().getOffset();
            long bucket = a >> 16;
            PrintWriter pw = out.get(bucket);
            if (pw == null) {
                pw = new PrintWriter(new FileWriter(new File(dir, String.format("code_%05x.c", bucket << 16))));
                out.put(bucket, pw);
            }
            DecompileResults r = di.decompileFunction(f, 60, monitor);
            pw.printf("// ===== %08x %s =====%n", a, f.getName());
            if (r != null && r.decompileCompleted()) {
                pw.println(r.getDecompiledFunction().getC());
                n++;
            } else {
                pw.println("// decompile failed: " + (r == null ? "null" : r.getErrorMessage()));
                bad++;
            }
        }
        for (PrintWriter pw : out.values()) pw.close();
        di.dispose();
        println("HordeExport: decompiled " + n + ", failed " + bad);
    }
}
