// Prepares the Ghidra program made from extracted/re/horde_flat.bin (raw x86-32, base 0x10000):
// adds the Watcom register calling convention, splits code and data, creates the functions
// listed in extracted/ghidra/funcs.txt and makes __watcall the default.
// Run as a -preScript of analyzeHeadless (see tools/ghidra/run.sh).
// @category AmiHorde

import ghidra.app.script.GhidraScript;
import ghidra.program.database.SpecExtension;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.mem.MemoryBlock;

import java.io.BufferedReader;
import java.io.FileReader;

public class HordeSetup extends GhidraScript {

    static final String WATCALL =
        "<prototype name=\"__watcall\" extrapop=\"unknown\" stackshift=\"4\">\n" +
        "  <input>\n" +
        "    <pentry minsize=\"1\" maxsize=\"4\"><register name=\"EAX\"/></pentry>\n" +
        "    <pentry minsize=\"1\" maxsize=\"4\"><register name=\"EDX\"/></pentry>\n" +
        "    <pentry minsize=\"1\" maxsize=\"4\"><register name=\"EBX\"/></pentry>\n" +
        "    <pentry minsize=\"1\" maxsize=\"4\"><register name=\"ECX\"/></pentry>\n" +
        "    <pentry minsize=\"1\" maxsize=\"500\" align=\"4\"><addr offset=\"4\" space=\"stack\"/></pentry>\n" +
        "  </input>\n" +
        "  <output>\n" +
        "    <pentry minsize=\"1\" maxsize=\"4\"><register name=\"EAX\"/></pentry>\n" +
        "  </output>\n" +
        "  <unaffected>\n" +
        "    <register name=\"EBX\"/><register name=\"ECX\"/><register name=\"EDX\"/>\n" +
        "    <register name=\"ESI\"/><register name=\"EDI\"/><register name=\"EBP\"/>\n" +
        "    <register name=\"ESP\"/><register name=\"DF\"/>\n" +
        "  </unaffected>\n" +
        "</prototype>\n";

    @Override
    public void run() throws Exception {
        String root = getScriptArgs().length > 0 ? getScriptArgs()[0] : ".";

        SpecExtension ext = new SpecExtension(currentProgram);
        ext.addReplaceCompilerSpecExtension(WATCALL, monitor);

        // code object 0x10000..0x4A172 executable, the rest data
        Memory mem = currentProgram.getMemory();
        MemoryBlock blk = mem.getBlock(toAddr(0x10000));
        mem.split(blk, toAddr(0x50000));
        MemoryBlock code = mem.getBlock(toAddr(0x10000));
        code.setName("code");
        code.setExecute(true);
        code.setWrite(false);
        MemoryBlock rest = mem.getBlock(toAddr(0x50000));
        mem.split(rest, toAddr(0x60000));
        MemoryBlock code16 = mem.getBlock(toAddr(0x50000));
        code16.setName("code16");
        code16.setExecute(false);
        MemoryBlock data = mem.getBlock(toAddr(0x60000));
        data.setName("data");
        data.setExecute(false);

        currentProgram.getFunctionManager().getCallingConvention("__watcall");
        int n = 0;
        try (BufferedReader br = new BufferedReader(new FileReader(root + "/extracted/ghidra/funcs.txt"))) {
            String line;
            while ((line = br.readLine()) != null) {
                line = line.trim();
                if (line.isEmpty()) continue;
                Address a = toAddr(Long.parseLong(line, 16));
                disassemble(a);
                Function f = getFunctionAt(a);
                if (f == null) f = createFunction(a, null);
                if (f != null) {
                    f.setCallingConvention("__watcall");
                    n++;
                }
            }
        }
        addEntryPoint(toAddr(0x34074));
        createLabel(toAddr(0x34074), "_start", true);
        createLabel(toAddr(0x68F38), "g_state", true);
        println("HordeSetup: functions created " + n);
    }
}
