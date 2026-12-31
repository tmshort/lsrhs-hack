/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.data.*;
import java.io.*;
import java.util.*;

public class DumpAll extends GhidraScript {
  public void run() throws Exception {
    String out = getScriptArgs()[0];
    PrintWriter idx = new PrintWriter(out + "/functions.txt");
    PrintWriter dec = new PrintWriter(out + "/decomp.c");
    DecompInterface di = new DecompInterface();
    di.openProgram(currentProgram);
    int n = 0;
    for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
      n++;
      Set<String> strs = new LinkedHashSet<>();
      Set<String> callees = new LinkedHashSet<>();
      for (Address a : f.getBody().getAddresses(true)) {
        Instruction ins = currentProgram.getListing().getInstructionAt(a);
        if (ins == null) continue;
        for (Reference r : ins.getReferencesFrom()) {
          Data d = currentProgram.getListing().getDataAt(r.getToAddress());
          if (d != null && d.hasStringValue()) strs.add(String.valueOf(d.getValue()));
          if (r.getReferenceType().isCall()) {
            Function c = currentProgram.getFunctionManager().getFunctionAt(r.getToAddress());
            if (c != null) callees.add(c.getName());
          }
        }
      }
      idx.println("== " + f.getName() + " @ " + f.getEntryPoint() + " size=" + f.getBody().getNumAddresses());
      idx.println("   calls: " + callees);
      for (String s : strs) idx.println("   str: " + s.replace("\n","\\n"));
      DecompileResults r = di.decompileFunction(f, 60, monitor);
      dec.println("/* ---- " + f.getName() + " @ " + f.getEntryPoint() + " ---- */");
      if (r.decompileCompleted()) dec.println(r.getDecompiledFunction().getC());
      else dec.println("/* decompile failed: " + r.getErrorMessage() + " */");
    }
    idx.close(); dec.close();
    println("functions: " + n);
  }
}
