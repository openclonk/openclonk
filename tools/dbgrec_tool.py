#!/usr/bin/env python3
"""Inspect and compare OpenClonk external debug record files.

A debug record is written by replaying a recording with
  openclonk-server --debugrecwrite=FILE RECORD
(and checked with --debugrecread=FILE). Each packet is
  int32 type, int32 size, size bytes of data.

To compare records from two machines without moving the big files, both
sides compute small digests, which are compared as text:

  dbgrec_tool.py blocks A.dbg --block 5000 > a.txt      # on machine A
  dbgrec_tool.py diff B.dbg a.txt --block 5000          # on machine B
      -> first block whose checksum differs
  dbgrec_tool.py packets A.dbg --from N --to M > p.txt  # on machine A
  dbgrec_tool.py diff B.dbg p.txt                       # on machine B
      -> first differing packet, with a dump of it
  dbgrec_tool.py show A.dbg --index I --context 5       # dump packets
"""

import argparse
import struct
import sys
import zlib

TYPE_NAMES = {
	0x00: "Ctrl", 0x01: "CtrlPkt", 0x02: "Frame", 0x10: "End", 0x20: "Log", 0x30: "File",
	0x81: "DbgFrame", 0x82: "Block", 0x83: "SetPix", 0x84: "ExecObj", 0x85: "Random",
	0x86: "Rn3", 0x87: "MMC", 0x88: "MMD", 0x89: "CrObj", 0x8A: "DsObj", 0x8B: "GetPix",
	0x8C: "RotVtx1", 0x8D: "RotVtx2", 0x8E: "ExecPXS", 0x8F: "Sin", 0x90: "Cos", 0x91: "Map",
	0x92: "Ls", 0x93: "MCT1", 0x94: "MCT2", 0x9A: "AulFunc", 0x9B: "ObjCom", 0x9C: "PlrCom",
	0x9D: "PlrInCom", 0x9E: "MatScan", 0x9F: "MatScanDo", 0xA0: "Area", 0xA1: "MenuAdd",
	0xA2: "MenuAddC", 0xA3: "OCF", 0xA4: "DirectExec", 0xA5: "Definition",
	0xA6: "SetProperty", 0xC0: "Custom", 0xFF: "Undefined",
}
DBG_FRAME = 0x81


def packets(path):
	"""Yield (index, frame, type, data); frame is the last DbgFrame value seen."""
	frame = -1
	with open(path, "rb") as f:
		index = 0
		while True:
			head = f.read(8)
			if len(head) < 8:
				return
			ptype, size = struct.unpack("<ii", head)
			data = f.read(size)
			if len(data) < size:
				return
			if ptype == DBG_FRAME and size >= 4:
				frame = struct.unpack_from("<i", data)[0]
			yield index, frame, ptype, data
			index += 1


def crc(ptype, data):
	return zlib.crc32(data, zlib.crc32(struct.pack("<i", ptype))) & 0xFFFFFFFF


def type_name(ptype):
	return TYPE_NAMES.get(ptype, "0x%x" % ptype)


def cmd_blocks(args):
	block_crc, first_frame, count, index = 0, None, 0, 0
	for index, frame, ptype, data in packets(args.file):
		if count == 0:
			first_frame = frame
		block_crc = zlib.crc32(struct.pack("<I", crc(ptype, data)), block_crc)
		count += 1
		if count == args.block:
			print("B %d %d %08x" % (index // args.block, first_frame, block_crc & 0xFFFFFFFF))
			block_crc, count = 0, 0
	if count:
		print("B %d %d %08x" % ((index // args.block), first_frame, block_crc & 0xFFFFFFFF))


def cmd_packets(args):
	if args.compact:
		# "Q first_index" followed by the packet checksums, 10 per line
		crcs = []
		for index, frame, ptype, data in packets(args.file):
			if index > args.end:
				break
			if index >= args.start:
				crcs.append("%08x" % crc(ptype, data))
		print("Q %d" % args.start)
		for i in range(0, len(crcs), 10):
			print(" ".join(crcs[i:i + 10]))
		return
	for index, frame, ptype, data in packets(args.file):
		if index < args.start:
			continue
		if index > args.end:
			break
		print("P %d %d %s %d %08x" % (index, frame, type_name(ptype), len(data), crc(ptype, data)))


def dump(index, frame, ptype, data, limit):
	text = "".join(chr(b) if 32 <= b < 127 else "." for b in data[:limit])
	print("#%d frame %d %s size %d" % (index, frame, type_name(ptype), len(data)))
	print("  hex:  " + data[:limit].hex(" "))
	print("  text: " + text)
	if len(data) % 4 == 0 and len(data) <= 64:
		print("  int32: " + " ".join(str(v) for v in struct.unpack("<%di" % (len(data) // 4), data)))


def cmd_show(args):
	lo, hi = args.index - args.context, args.index + args.context
	for index, frame, ptype, data in packets(args.file):
		if index > hi:
			break
		if index >= lo:
			dump(index, frame, ptype, data, args.limit)


def cmd_diff(args):
	lines = open(args.digest).read().split("\n")
	if lines and lines[0].startswith("Q "):
		# compact packet level: "Q start" and checksums
		start = int(lines[0].split()[1])
		crcs = " ".join(lines[1:]).split()
		prev = []
		for index, frame, ptype, data in packets(args.file):
			if index < start:
				continue
			k = index - start
			if k >= len(crcs):
				break
			if crcs[k] != "%08x" % crc(ptype, data):
				print("first differing packet %d (frame here %d); packets before it and the packet here:" % (index, frame))
				for p in prev[-args.context:]:
					dump(p[0], p[1], p[2], p[3], args.limit)
				print("--- differing packet (here):")
				dump(index, frame, ptype, data, args.limit)
				return
			prev.append((index, frame, ptype, data))
			prev = prev[-args.context:]
		print("no differing packet in the given range")
		return
	other = [line.split() for line in lines if line[:2] in ("B ", "P ")]
	if not other:
		sys.exit("no digest lines in " + args.digest)
	if other[0][0] == "B":
		# block level: find the first differing block
		block_crc, count, first_frame = 0, 0, None
		want = {int(o[1]): (int(o[2]), o[3]) for o in other}
		for index, frame, ptype, data in packets(args.file):
			if count == 0:
				first_frame = frame
			block_crc = zlib.crc32(struct.pack("<I", crc(ptype, data)), block_crc)
			count += 1
			if count == args.block:
				b = index // args.block
				theirs = want.get(b)
				ours = "%08x" % (block_crc & 0xFFFFFFFF)
				if theirs is None or theirs[1] != ours:
					print("first differing block %d (packets %d..%d), frame here %d, frame there %s" % (
						b, b * args.block, (b + 1) * args.block - 1, first_frame,
						theirs[0] if theirs else "?"))
					return
				block_crc, count = 0, 0
		print("no differing complete block found")
	else:
		# packet level: compare per packet and dump the first differing one
		theirs = {int(o[1]): o for o in other}
		start = min(theirs)
		prev = []
		for index, frame, ptype, data in packets(args.file):
			if index < start:
				continue
			if index not in theirs:
				break
			o = theirs[index]
			if o[3] != type_name(ptype) or int(o[4]) != len(data) or o[5] != "%08x" % crc(ptype, data):
				print("first differing packet %d: there frame %s %s size %s; here:" % (index, o[2], o[3], o[4]))
				for p in prev[-args.context:]:
					dump(p[0], p[1], p[2], p[3], args.limit)
				print("--- differing packet (here):")
				dump(index, frame, ptype, data, args.limit)
				return
			prev.append((index, frame, ptype, data))
		print("no differing packet in the given range")


def main():
	ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	sub = ap.add_subparsers(dest="cmd", required=True)
	p = sub.add_parser("blocks"); p.add_argument("file"); p.add_argument("--block", type=int, default=5000)
	p = sub.add_parser("packets"); p.add_argument("file"); p.add_argument("--from", dest="start", type=int, required=True); p.add_argument("--to", dest="end", type=int, required=True); p.add_argument("--compact", action="store_true")
	p = sub.add_parser("show"); p.add_argument("file"); p.add_argument("--index", type=int, required=True); p.add_argument("--context", type=int, default=5); p.add_argument("--limit", type=int, default=160)
	p = sub.add_parser("diff"); p.add_argument("file"); p.add_argument("digest"); p.add_argument("--block", type=int, default=5000); p.add_argument("--context", type=int, default=8); p.add_argument("--limit", type=int, default=160)
	args = ap.parse_args()
	{"blocks": cmd_blocks, "packets": cmd_packets, "show": cmd_show, "diff": cmd_diff}[args.cmd](args)


if __name__ == "__main__":
	main()
