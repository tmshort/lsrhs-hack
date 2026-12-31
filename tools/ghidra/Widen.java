/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.program.model.mem.*;
import ghidra.app.cmd.disassemble.*;
import ghidra.app.cmd.function.CreateFunctionCmd;
import java.util.*;

public class Widen extends GhidraScript {
  public void run() throws Exception {
    Memory m = currentProgram.getMemory();
    Address base = currentProgram.getAddressFactory().getAddress("1000:0000");
    int created = 0, pass = 0, added;
    do {
      added = 0; pass++;
      for (int off = 0; off < 0xf83a; off++) {
        Address a = base.add(off);
        if (m.getByte(a) != 0x55) continue;
        int b1 = m.getByte(a.add(1)) & 0xff, b2 = m.getByte(a.add(2)) & 0xff;
        int b3 = m.getByte(a.add(3)) & 0xff, b4 = m.getByte(a.add(4)) & 0xff, b5 = m.getByte(a.add(5)) & 0xff, b6 = m.getByte(a.add(6)) & 0xff;
        boolean pro = (b1 == 0x8b && b2 == 0xec) || (b1 == 0x83 && b2 == 0xec && b4 == 0x8b && b5 == 0xec) || (b1 == 0x81 && b2 == 0xec && b5 == 0x8b && b6 == 0xec);
        if (!pro) continue;
        if (currentProgram.getFunctionManager().getFunctionContaining(a) != null) continue;
        // don't clobber existing defined instructions mid-body
        Instruction ex = currentProgram.getListing().getInstructionContaining(a);
        if (ex != null && !ex.getAddress().equals(a)) continue;
        new DisassembleCommand(a, null, true).applyTo(currentProgram, monitor);
        if (new CreateFunctionCmd(a).applyTo(currentProgram, monitor)) { created++; added++; }
      }
      // also functions reached by calls to undefined targets
      for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
        if (!ins.getFlowType().isCall()) continue;
        for (Address t : ins.getFlows()) {
          if (!t.getAddressSpace().equals(base.getAddressSpace())) continue;
          if (currentProgram.getFunctionManager().getFunctionAt(t) != null) continue;
          if (currentProgram.getFunctionManager().getFunctionContaining(t) != null) continue;
          new DisassembleCommand(t, null, true).applyTo(currentProgram, monitor);
          if (new CreateFunctionCmd(t).applyTo(currentProgram, monitor)) { created++; added++; }
        }
      }
    } while (added > 0 && pass < 6);
    long bytes = 0; int n = 0;
    for (Function f : currentProgram.getFunctionManager().getFunctions(true)) { n++; bytes += f.getBody().getNumAddresses(); }
    println("created=" + created + " total functions=" + n + " bytes=" + bytes);
  }
}
