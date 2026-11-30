#!/usr/bin/env python3
# license:BSD-3-Clause
"""
m6809fast.py - the 6809 core's instructions, from MAME's m6809.lst and
base6x09.lst, as one C++ member function a routine of the listing, with no
points where an instruction is set aside mid-way:

    tools/m6809fast.py namcos1/cpu/m6809.lst namcos1/cpu

writes m6809_fast_decl.h (the declarations, included in class m6809_cpu)
and m6809_fast.hxx (the definitions, included in m6809.cpp).

MAME's tools/m6809make.py (Olivier Galibert) turns the listing into a state
machine: every bus cycle (a line marked '@') may end the run, the state is
pushed and the instruction resumes at the next run, so that a slice ends at
its exact cycle. That costs a state dispatch for every routine called and a
test for every cycle. Here an instruction always runs whole: a run ends at
the first instruction boundary at or after its budget, and what it ran over
is taken from the next run (m_icount goes below 0). The cycles, the bus
accesses and their order within an instruction are the listing's own.

The listing's forms:
    LABEL:          a routine (a member function r_LABEL)
    %NAME;          calls the routine NAME (r_NAME())
    goto NAME;      continues with NAME and returns when it does
    return;         the routine's end
    @statement      a bus cycle (the '@' is dropped)
A routine that does not end in a return or a goto falls into the next one.

SYNC and CWAI wait for an interrupt cycle by cycle (eat_remaining in a
loop); they are written out here: the wait ends the run (m_wait) and resumes
at the next one (resume_wait).
"""
import io
import re
import sys

# The routines inlined into their callers: the opcode fetch (into MAIN) and
# the short addressing modes. Every other routine is one function in SRAM,
# called directly (the first page's switch too: the other pages fall back to
# it): inlined into the 400 cases of the opcode switches, the operations and
# their operand accesses (a switch on the addressing mode each) would not fit
# SRAM.
INLINE = {"DISPATCH01", "DIRECT", "EXTENDED"}

OVERRIDES = {
    "SYNC": """\
	// SYNC stops processing instructions until an interrupt request happens.
	// This doesn't require the corresponding interrupt to be enabled: if it
	// is disabled, execution continues with the next instruction.
	dummy_read_opcode_arg(0);
	m_syncack_write_func(1);
	r_SYNC_wait();
""",
    "CWAI": """\
	m_cc &= read_opcode_arg();
	dummy_read_opcode_arg(0);
	dummy_vma(1);

	m_cc |= CC_E;
	set_regop16(m_s);
	m_temp.w = entire_state_registers();
	r_PUSH_REGISTERS();
	r_CWAI_wait();
""",
}

EXTRA = {

    # the waits: the rest of SYNC and CWAI after their loop; a run that ends
    # in the loop sets m_wait, and the next run resumes here
    "SYNC_wait": """\
	if (!m_nmi_asserted && !m_firq_line && !m_irq_line)
	{
		eat_remaining();
		m_wait = WAIT_SYNC;
		return;
	}
	m_wait = 0;
	m_syncack_write_func(0);
	eat(1);
""",
    "CWAI_wait": """\
	if ((m_ea.w = get_pending_interrupt()) == 0)
	{
		eat_remaining();
		m_wait = WAIT_CWAI;
		return;
	}
	m_wait = 0;

	if (m_nmi_asserted)
		m_nmi_asserted = false;

	set_ea(m_ea.w); // need to do this to set the addressing mode
	m_cc |= CC_I | (m_ea.w != VECTOR_IRQ ? CC_F : 0);

	// invoke standard interrupt callback for MAME core
	switch (m_ea.w)
	{
		case VECTOR_NMI:    standard_irq_callback(INPUT_LINE_NMI, m_pc.w); break;
		case VECTOR_FIRQ:   standard_irq_callback(M6809_FIRQ_LINE, m_pc.w); break;
		case VECTOR_IRQ:    standard_irq_callback(M6809_IRQ_LINE, m_pc.w); break;
		default:            break;
	}

	r_INTERRUPT_VECTOR();
""",
}


def load(fname):
    path = fname.rpartition('/')[0]
    path = path + '/' if path else ''
    out = []
    for line in io.open(fname).read().split('\n'):
        if line.startswith('#include'):
            out += load(path + line.split('"')[1])
        else:
            out.append(line)
    return out


def main():
    src, outdir = sys.argv[1], sys.argv[2]
    lines = load(src)
    # routines: label lines at column 0
    blocks, order, cur = {}, [], None
    for line in lines:
        m = re.match(r'^([A-Za-z_][A-Za-z0-9_]*):\s*$', line)
        if m:
            cur = m.group(1)
            order.append(cur)
            blocks[cur] = []
        elif cur is not None:
            blocks[cur].append(line)
        # lines before the first label: the license header, dropped
    names = set(order)

    def call(name):
        if name not in names and name not in EXTRA:
            sys.exit("unknown routine " + name)
        return "r_%s()" % name

    def convert(name, body):
        text = '\n'.join(body)
        # split as m6809make.py does: at line ends and at '; ' (several
        # statements on a line)
        parts = re.split(r'(\n|; *\n?)', text)
        stmts = []
        for i in range(0, len(parts) - 1, 2):
            stmts.append(parts[i] + parts[i + 1])
        if len(parts) % 2:
            stmts.append(parts[-1])
        out = []
        for st in stmts:
            m = re.match(r'^(\s*(?:[A-Za-z0-9_\t ]+:\s*)*)%(\w+)(\*?)\s*;?(\s*)$', st, re.S)
            if m:
                pre, rname, star, tail = m.groups()
                if star:
                    st = pre + "if (is_register_register_op_16_bit()) %s; else %s;" % (call(rname + "16"), call(rname + "8")) + tail
                else:
                    st = pre + call(rname) + ";" + tail
            else:
                st = re.sub(r'^(\s*)@', r'\1', st)
            st = re.sub(r'goto\s+(\w+)\s*;', lambda g: "{ %s; return; }" % call(g.group(1)), st)
            out.append(st)
        code = ''.join(out).rstrip()
        # does the routine end (an unconditional return or goto as its last
        # statement), or fall into the next one?
        last = [st.strip() for st in stmts if st.strip() and not st.strip().startswith('//')]
        ends = bool(last) and (last[-1] == 'return;' or re.match(r'^goto\s+\w+\s*;$', last[-1]) is not None)
        return code, ends

    decl, defs = [], []
    for idx, name in enumerate(order):
        if name in OVERRIDES:
            code, ends = OVERRIDES[name].rstrip(), True
        else:
            code, ends = convert(name, blocks[name])
        # falling into the next routine
        if not ends:
            if idx + 1 >= len(order):
                sys.exit("routine %s falls off the end" % name)
            code += "\n\t%s;" % call(order[idx + 1])
        attr = "M6809_FORCE_INLINE" if name in INLINE else "M6809_HOT __attribute__((noinline))"
        decl.append("    %s void r_%s();" % ("M6809_FORCE_INLINE" if name in INLINE else "", name))
        defs.append("%s void m6809_cpu::r_%s()\n{\n%s\n}\n" % (attr, name, code))
    for name, code in EXTRA.items():
        decl.append("    void r_%s();" % name)
        defs.append("M6809_HOT __attribute__((noinline)) void m6809_cpu::r_%s()\n{\n%s}\n" % (name, code))

    hdr = ("// license:BSD-3-Clause\n// copyright-holders:Nathan Woods\n"
           "// Generated by tools/m6809fast.py from m6809.lst and base6x09.lst - do not edit.\n")
    with open(outdir + '/m6809_fast_decl.h', 'w') as f:
        f.write(hdr + '\n'.join(decl) + '\n')
    with open(outdir + '/m6809_fast.hxx', 'w') as f:
        f.write(hdr + '\n' + '\n'.join(defs))


main()
