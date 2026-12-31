/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.program.model.scalar.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class Strs extends GhidraScript {
  String cstr(long off) throws Exception {
    Address a = currentProgram.getAddressFactory().getAddress(String.format("1f84:%04x", off));
    StringBuilder sb = new StringBuilder();
    for (int i = 0; i < 120; i++) {
      byte b = currentProgram.getMemory().getByte(a.add(i));
      if (b == 0) break;
      if (b < 32 && b != 10 && b != 9) return null;
      sb.append(b == 10 ? "\\n" : String.valueOf((char)(b & 0xff)));
    }
    return sb.length() >= 4 ? sb.toString() : null;
  }
  public void run() throws Exception {
    String out = getScriptArgs()[0];
    PrintWriter idx = new PrintWriter(out + "/functions2.txt");
    for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
      Set<String> strs = new LinkedHashSet<>();
      Set<String> callees = new LinkedHashSet<>();
      for (Instruction ins : currentProgram.getListing().getInstructions(f.getBody(), true)) {
        for (int op = 0; op < ins.getNumOperands(); op++)
          for (Object o : ins.getOpObjects(op))
            if (o instanceof Scalar) {
              long v = ((Scalar)o).getUnsignedValue();
              if (v > 0x20 && v < 0x4ff4) { try { String s = cstr(v); if (s != null) strs.add(s);} catch (Exception e) {} }
            }
        for (Reference r : ins.getReferencesFrom())
          if (r.getReferenceType().isCall()) {
            Function c = currentProgram.getFunctionManager().getFunctionAt(r.getToAddress());
            if (c != null) callees.add(c.getName().replace("FUN_1000_","f"));
          }
      }
      idx.println("== " + f.getName().replace("FUN_1000_","f") + " size=" + f.getBody().getNumAddresses() + " calls=" + callees);
      for (String s : strs) idx.println("   \"" + s + "\"");
    }
    idx.close();
  }
}
