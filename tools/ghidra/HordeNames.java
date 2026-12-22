// Applies our own names from tools/ghidra/names.txt (lines: hex_address name [# note]).
// A function at the address is renamed, otherwise a global label is created.
// @category AmiHorde

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.SourceType;
import ghidra.program.model.symbol.Symbol;

import java.io.BufferedReader;
import java.io.FileReader;

public class HordeNames extends GhidraScript {
    @Override
    public void run() throws Exception {
        String root = getScriptArgs().length > 0 ? getScriptArgs()[0] : ".";
        int nf = 0, nl = 0;
        try (BufferedReader br = new BufferedReader(new FileReader(root + "/tools/ghidra/names.txt"))) {
            String line;
            while ((line = br.readLine()) != null) {
                int h = line.indexOf('#');
                if (h >= 0) line = line.substring(0, h);
                line = line.trim();
                if (line.isEmpty()) continue;
                String[] p = line.split("\\s+");
                if (p.length < 2) continue;
                Address a = toAddr(Long.parseLong(p[0], 16));
                Function f = getFunctionAt(a);
                if (f == null && a.getOffset() < 0x4A200) {
                    disassemble(a);
                    f = createFunction(a, null);
                    if (f != null) f.setCallingConvention("__watcall");
                }
                if (f != null) {
                    f.setName(p[1], SourceType.USER_DEFINED);
                    nf++;
                } else {
                    Symbol s = getSymbolAt(a);
                    if (s != null && s.getSource() != SourceType.DEFAULT) s.setName(p[1], SourceType.USER_DEFINED);
                    else createLabel(a, p[1], true);
                    nl++;
                }
            }
        }
        println("HordeNames: functions " + nf + ", labels " + nl);
    }
}
