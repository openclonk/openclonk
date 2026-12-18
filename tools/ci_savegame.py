#!/usr/bin/env python3
"""Check that a savegame resumes exactly where the game was saved.

Runs the ProfileSlice test scenario with --save-at-frame=N:path, which
synchronizes the game at frame N, saves it and lets the run continue to the
end. A second server process then loads that savegame and plays it to the
end. Both runs must log the same ProfileSlice checksum, otherwise some
state was lost or changed by saving and loading.

The save is made at a synchronization point because savegames do not store
the state of the synchronized random number generator: loading a game
reseeds it, and so does the synchronization before saving. The resumed game
is started with the same --seed as the original one.

The game has a local player, which ProfileSlice eliminates right away and
the engine removes 60 frames later. An earlier savegame has to resume that
player, so the resumed run gets the player file too. The runs must also end
with the same sync values (the ones the network compares to detect
desyncs). A case can end the runs early, before ProfileSlice logs its
checksum, then only the sync values are compared.

Every server process gets its own temp directory: the engine picks temp file
names that processes running side by side can share.

usage: ci_savegame.py <build dir> [--jobs=N] [seed:length:frame[:end frame] ...]
"""
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, TIMEOUT_SCALE, WINDOWS, keep_log, provide_data, test_jobs

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'ProfileSlice.ocs')
TIMEOUT = 300 * TIMEOUT_SCALE
# The server keeps running after the game is over, so every run is ended
# with --quit-after-frames. That shuts the engine down properly, which
# finishes records, unlike killing the process.

# Seed, length, save frame and optionally the frame to end the runs at.
# With length 1 each of the five phases takes 360 frames: frame 1000 is in
# the liquids phase, frame 1500 in the explosions phase with burning
# objects. At frame 30 the eliminated player is still in the game. The
# engine removes it at frame 59, so at frame 58 a resumed game that removed
# it a frame or more too early is one object short.
CASES = [(42, 1, 1000), (7, 1, 1500), (42, 1, 30, 58)]

ERROR_LINE = re.compile(r'^(?:\[[\d:]+\] )?((?:FATAL )?ERROR: .*|.*Assertion.*failed.*|==\d+==ERROR: \w+Sanitizer.*)$', re.M)
CHECKSUM = re.compile(r'ProfileSlice: checksum=(\d+)')
# "Quitting after 1900 frames, sync value 1a2b3c4d (Frm 1900 Ctrl 1900 ...)"
SYNC_VALUES = re.compile(r'Quitting after \d+ frames, sync value [0-9a-f]+ \((.*)\)')


def make_userdata():
	userdata = tempfile.mkdtemp(prefix='oc-ci-')
	with open(os.path.join(userdata, 'config.txt'), 'w') as f:
		path = os.path.join(userdata, '').replace('\\', '\\\\')
		f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % path)
	return userdata


def make_player(userdata):
	player = os.path.join(userdata, 'Tester.ocp')
	os.mkdir(player)
	with open(os.path.join(player, 'Player.txt'), 'w') as f:
		f.write('[Player]\nName=Tester\n')
	return player


def end_frame(length):
	"""A frame shortly after ProfileSlice has ended the game."""
	# Five phases of 360 frames each per unit of length.
	return 5 * 360 * length + 100


def run_server(server, userdata, args, name, timeout=TIMEOUT):
	"""Run the server until it quits (pass --quit-after-frames), return its log."""
	log_path = os.path.join(userdata, name + '.log')
	args = [server, '--unthrottled', '--config=' + os.path.join(userdata, 'config.txt'), '--language=US'] + args
	with open(log_path, 'w') as log:
		# The server quits when stdin closes, so keep a pipe open.
		env = dict(os.environ, TMPDIR=userdata, TMP=userdata, TEMP=userdata)
		proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, env=env)
		try:
			proc.wait(timeout=timeout)
		except subprocess.TimeoutExpired:
			proc.kill()
			proc.wait()
			log.write('\n*** timed out after %ds\n' % timeout)
		proc.stdin.close()
	keep_log(log_path, name)
	with open(log_path, errors='replace') as f:
		return f.read()


def checksum(text):
	match = CHECKSUM.search(text)
	return int(match.group(1)) if match else None


def sync_values(text):
	"""The sync values at the end, without the control tick, which counts from the start of each run."""
	match = SYNC_VALUES.search(text)
	return re.sub(r' Ctrl \d+', '', match.group(1)) if match else None


def run(server, seed, length, frame, end=None):
	"""Save at the given frame and resume, return (ok, message, logs)."""
	userdata = make_userdata()
	player = make_player(userdata)
	try:
		save = os.path.join(userdata, 'Save.ocs')
		quit = '--quit-after-frames=%d' % (end or end_frame(length))
		saving = run_server(server, userdata, ['--seed=%d' % seed, '--scenpar=Length=%d' % length, quit,
		                                       '--save-at-frame=%d:%s' % (frame, save), SCENARIO, player], 'saving')
		logs = [('saving run', saving)]
		problems = []
		if 'Saved game at frame %d' % frame not in saving:
			problems.append('no savegame written')
		else:
			# Same seed: loading reseeds the random number generator with it.
			# The player file is saved when the player is removed. After that
			# the player would join the resumed game as a new one.
			removed = 'Saving player file' in saving[:saving.index('Saved game at frame')]
			resumed = run_server(server, userdata, ['--seed=%d' % seed, quit, save] + ([] if removed else [player]), 'resumed')
			logs.append(('resumed run', resumed))
			if 'Game resumed' not in resumed or 'ProfileSlice: start' in resumed:
				problems.append('savegame did not resume')
			# A run that ends early ends before ProfileSlice logs its checksum.
			expected, actual = checksum(saving), checksum(resumed)
			if not end and (expected is None or actual is None):
				problems.append('no checksum')
			elif expected != actual:
				problems.append('checksum %s after resuming, %s without' % (actual, expected))
			expected_sync, actual_sync = sync_values(saving), sync_values(resumed)
			if expected_sync is None or actual_sync is None:
				problems.append('no sync values')
			elif expected_sync != actual_sync:
				problems.append('sync values after resuming: %s, without: %s' % (actual_sync, expected_sync))
			for label, text in logs:
				errors = ERROR_LINE.findall(text)
				if errors:
					problems.append('%s: %s' % (label, errors[0]))
		if problems:
			return False, '; '.join(problems), logs
		return True, ('checksum %d' % expected) if expected is not None else 'sync values', logs
	finally:
		shutil.rmtree(userdata, ignore_errors=True)


def check_object_references(server):
	"""Exercise both handle-backed and direct references across a save/load."""
	userdata = make_userdata()
	try:
		player = make_player(userdata)
		save = os.path.join(userdata, 'Commands.ocs')
		actions = os.path.join(userdata, 'commands.txt')
		setup = ('f10:script:var owner = CreateObject(Rock, 100, 100); owner.command_probe = true; '
		         'var a = CreateObject(Rock, 110, 100), b = CreateObject(Rock, 120, 100); '
		         'a.first_probe = true; b.second_probe = true; owner->SetCommand("Wait", a, 300, 0, b)\n')
		check = ('f35:script:var owner = FindObject(Find_Property("command_probe")); '
		         'var a = owner->GetCommand(1), b = owner->GetCommand(4); '
		         'if (!a || !b || !a.first_probe || !b.second_probe) return; '
		         'a->SetObjectStatus(C4OS_INACTIVE, false); a->SetObjectStatus(C4OS_NORMAL); '
		         'if (owner->GetCommand(1) != a) return; '
		         'a->SetObjectStatus(C4OS_INACTIVE, true); a->SetObjectStatus(C4OS_NORMAL); '
		         'if (owner->GetCommand(1) || owner->GetCommand(4) != b) return; '
		         'b->RemoveObject(); if (b || owner->GetCommand(4)) return; '
		         'Log("Command references verified")\n')
		# Exercise command callbacks that synchronously delete the actor or target.
		# Acquire uses its first ExecuteCommand to initialize the search range.
		check += ('f36:script:var actor = CreateObject(Rock, 100, 100); '
		          'actor.ControlCommandAcquire = actor.RemoveObject; '
		          'actor->SetCommand("Acquire", nil, 0, 0, nil, Rock); '
		          'actor->ExecuteCommand(); actor->ExecuteCommand(); if (actor) return; '
		          'var box = CreateObject(Chest, 130, 100), owner = box->CreateContents(Rock), '
		          'item = box->CreateContents(Rock); box.RejectContents = box.RemoveObject; '
		          'owner->SetCommand("Get", item); owner->ExecuteCommand(); '
		          'if (box || owner || item) return; Log("Command callbacks verified")\n')
		# Use different objects for the mesh and the rotation source, so the mesh
		# must stop its animation when only the source is removed.
		setup += ('f12:script:var mesh = CreateObject(Clonk, 100, 100), source = CreateObject(Rock, 120, 100); '
		          'mesh.mesh_probe = true; source.source_probe = true; '
		          'mesh->PlayAnimation("CloseEyes", 99, source->Anim_R(0, 100), Anim_Const(1000))\n'
		          'f13:script:var obj = CreateObject(Rock, 100, 100); obj.direct_probe = true; '
		          'obj->SetActionTargets(CreateObject(Rock, 110, 110), CreateObject(Rock, 120, 110)); '
		          'obj->SetObjectLayer(CreateObject(Rock, 90, 90))\n')
		check += ('f37:script:var mesh = FindObject(Find_Property("mesh_probe")); '
		          'if (mesh->GetRootAnimation(99) == nil) return; '
		          'FindObject(Find_Property("source_probe"))->RemoveObject(); Log("Mesh source removed")\n'
		          'f38:script:var obj = FindObject(Find_Property("direct_probe")); '
		          'var a = obj->GetActionTarget(0), b = obj->GetActionTarget(1), layer = obj->GetObjectLayer(); '
		          'if (!a || !b || !layer) return; a->RemoveObject(); '
		          'if (obj->GetActionTarget(0) || obj->GetActionTarget(1) != b) return; '
		          'b->RemoveObject(); layer->RemoveObject(); '
		          'if (!obj->GetActionTarget(1) && !obj->GetObjectLayer()) Log("Direct references cleared")\n'
		          'f42:script:var mesh = FindObject(Find_Property("mesh_probe")); '
		          'if (mesh->GetRootAnimation(99) == nil) Log("Mesh animation stopped")\n')
		# Attachments and graphics overlays require immediate cleanup on the
		# observing object even when the removed object has no references left.
		check += ('f43:script:var owner = CreateObject(Rock, 100, 100), source = CreateObject(Rock, 120, 110); '
		          'if (!owner->SetGraphics(nil, nil, 7, GFXOV_MODE_Object, nil, 0, source)) return; '
		          'if (owner->GetUnusedOverlayID(7) == 7) return; source->RemoveObject(); '
		          'if (owner->GetUnusedOverlayID(7) == 7) Log("Overlay removed")\n'
		          'f44:script:var parent = CreateObject(Clonk, 100, 100), child = CreateObject(Clonk, 110, 110); '
		          'var id = parent->AttachMesh(child, "Master", "Master"); if (id == nil) return; '
		          'child->RemoveObject(); if (!parent->DetachMesh(id)) Log("Mesh detached")\n')
		# Explicit activation calls OnSynchronized. Removing an inactive object
		# rejoins the main list only for delayed deletion and clears contents now.
		check += ('f45:script:var item = CreateObject(Rock, 100, 100); item.lifecycle_probe = true; '
		          'item->SetObjectStatus(C4OS_INACTIVE); '
		          'if (FindObject(Find_Property("lifecycle_probe"))) return; '
		          'item->SetObjectStatus(C4OS_NORMAL); '
		          'if (FindObject(Find_Property("lifecycle_probe")) != item) return; '
		          'item->SetObjectStatus(C4OS_INACTIVE); item->RemoveObject(); '
		          'if (!item && !FindObject(Find_Property("lifecycle_probe"))) Log("Inactive removal verified")\n'
		          'f46:script:var box = CreateObject(Lorry, 100, 100), child = box->CreateContents(Rock); '
		          'if (!child) return; box->SetObjectStatus(C4OS_INACTIVE); box->RemoveObject(); '
		          'if (box || child) return; box = CreateObject(Lorry, 100, 100); '
		          'child = box->CreateContents(Rock); box->RemoveObject(true); '
		          'if (!box && child && !child->Contained()) Log("Removal contents verified")\n')
		# Save an explicit controller override. Reassigning the same owner
		# must preserve it, while a genuine ownership change resets it.
		setup += ('f11:script:var p = GetPlayerByIndex(0, C4PT_Script); '
		          'var item = CreateObject(Rock, 100, 100, p); item.owner_probe = true; '
		          'item->SetController(NO_OWNER)\n')
		check += ('f47:script:var p = GetPlayerByIndex(0, C4PT_Script); '
		          'var item = FindObject(Find_Property("owner_probe"), Find_And(Find_Owner(p), Find_Controller(NO_OWNER))); '
		          'if (!item || !item->SetOwner(p) || item->GetController() != NO_OWNER) return; '
		          'if (item->SetOwner(99999) || item->SetController(99999) || item->GetOwner() != p) return; '
		          'if (!item->SetOwner(NO_OWNER) || !item->SetOwner(p) || item->GetController() != p) return; '
		          'Log("Ownership verified")\n')
		# ProfileSlice already has a script player. Add an ally and a departing
		# player, then let the normal control queue handle joins and removal.
		check += ('f48:script:CreateScriptPlayer("Ally", 0xabcdef, nil, CSPF_NoEliminationCheck); '
		          'CreateScriptPlayer("Leaving", 0x123456, nil, CSPF_NoEliminationCheck)\n'
		          'f60:script:var p = GetPlayerByIndex(2, C4PT_Script); if (p == NO_OWNER) return; '
		          'for (var i = 0; i < GetPlayerCount(); ++i) { var other = GetPlayerByIndex(i); '
		          'if (other != p) { SetHostility(p, other, false, true); SetHostility(other, p, false, true); } } '
		          'var item = CreateObject(Rock, 100, 100, p); item.transfer_probe = true; '
		          'item.sleeping = CreateObject(Rock, 120, 100, p); item.sleeping->SetObjectStatus(C4OS_INACTIVE, false); '
		          'EliminatePlayer(p, true)\n'
		          'f72:script:var item = FindObject(Find_Property("transfer_probe")), ally = GetPlayerByIndex(1, C4PT_Script); '
		          'if (!item || GetPlayerCount(C4PT_Script) != 2 || item->GetOwner() != ally || item->GetController() != ally) return; '
		          'item.sleeping->SetObjectStatus(C4OS_NORMAL); '
		          'if (item.sleeping->GetOwner() == ally && item.sleeping->GetController() == ally) Log("Owner transfer verified")\n')
		args = ['--seed=42', '--quit-after-frames=74', '--debug-actions=@' + actions]
		for name, script, extra in [
			('commands-saving', setup + check, ['--save-at-frame=30:' + save, SCENARIO]),
			('commands-resumed', check, [save]),
		]:
			with open(actions, 'w') as f:
				f.write(script)
			text = run_server(server, userdata, args + extra + [player], name)
			marker = 'Saved game at frame 30' if name == 'commands-saving' else 'Game resumed'
			lines = {re.sub(r'^\[[\d:]+\] ', '', line) for line in text.splitlines()}
			expected = {'Command references verified', 'Command callbacks verified',
			            'Mesh source removed', 'Direct references cleared', 'Mesh animation stopped',
			            'Overlay removed', 'Mesh detached', 'Inactive removal verified', 'Removal contents verified',
			            'Ownership verified', 'Owner transfer verified'}
			missing = expected - lines
			if marker not in text:
				missing.add(marker)
			if missing or ERROR_LINE.search(text):
				raise SystemExit(f'{name} failed, missing {sorted(missing)}\n' + text[-2000:])
		print('Object removal, ownership transfer and command, action, layer and mesh references across save/load - ok')
	finally:
		shutil.rmtree(userdata, ignore_errors=True)


def main():
	build_dir = os.path.abspath(sys.argv[1])
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	args = sys.argv[2:]
	jobs = [int(arg.split('=', 1)[1]) for arg in args if arg.startswith('--jobs=')]
	cases = [tuple(int(x) for x in spec.split(':')) for spec in args if not spec.startswith('--')] or CASES
	start = time.time()
	# The cases are independent, so run them side by side.
	with concurrent.futures.ThreadPoolExecutor(test_jobs(jobs[-1] if jobs else len(cases))) as pool:
		results = list(pool.map(lambda case: run(server, *case), cases))
	failed = False
	for case, (ok, message, logs) in zip(cases, results):
		seed, length, frame = case[:3]
		ending = ', ended at frame %d' % case[3] if len(case) > 3 else ''
		print('seed %d, length %d, saved at frame %d%s: %s - %s' % (seed, length, frame, ending, message, 'ok' if ok else 'FAILED'))
		if not ok:
			failed = True
			for label, text in logs:
				print('\n===== %s: end of log =====\n%s' % (label, text[-3000:]))
	if not any(not arg.startswith('--') for arg in args):
		check_object_references(server)
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if failed else 0)


if __name__ == '__main__':
	main()
