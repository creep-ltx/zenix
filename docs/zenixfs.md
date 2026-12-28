# ZenixFS - the native Zenix filesystem (design 2026-10-22; built; status last checked 2026-12-28)

**Status (2026-12-28):** the format is final for version 1 (`zenixfs-format.md`). The library in `zenixfs/` runs on the host and **inside Zenix**
(the `zfsd` server that `mount` starts, `mkfs.zenixfs`, `fsck.zenixfs`, on top of the mount table); ZenixFS can be the root filesystem (*verified* in FS-UAE, `tools/zroot-test.sh`, `tools/zroot-card-test.sh`, DESIGN D34, and run on the project's PiStorm A1200 and a 68060 A1200, 2026-11-04): only the kernel `kernel-zfs.bin` carries zfsd built in, the shipped system has it as the file `/sbin/zfsd` for mounts. *Verified* on the host (60+ random seeds, AddressSanitizer and UBSan): ~3000 random operations against a model,
`fsck` clean, remount; power-cut replay (every prefix of the recorded writes plus random subsets inside each flush epoch) always mounts, passes `fsck`, equals a committed state and is never
older than a durable commit - also on a volume of several map pages with one page in RAM; 600 random bit flips in metadata are detected or harmless; directory hash chains; full volume; orphans.
The tests were checked by mutation (no flush before the commit record, reuse of blocks freed in the same transaction: both make the power-cut test fail).
The free-space map is windowed (a few pages in RAM, default 8); nothing is allocated while a server runs. Not done: delayed allocation (data is placed when written), `keep=N`/snapshots,
data checksums, the defragmenter. Known limits: a write of more than about 30 blocks is not atomic across a
commit that cache pressure or the list of freed runs forces in its middle (each step is consistent, the whole write is not); a mount that had to fall back to an older commit is reported
in `zenixfs_stats.mount_damage` and the caller must tell the user; a name longer than 63 bytes does not fit the kernel's 64-byte directory entry and is listed as its start, `~` and its inode number, a name that opens it.

## 0. Try it on Linux (host tool, 2026-10-22)
```
cd zenixfs && make test        # the library tests and the tool round trip
make image                  # builds build/example.zenixfs (32 MB) holding a copy of these docs
build/zenixfs-tool mkfs disk.zenixfs 64 -l mydisk     # new 64 MB image (block size by size, -b 10|11|12, -c utf8)
build/zenixfs-tool put disk.zenixfs -r ~/some/folder /stuff
build/zenixfs-tool ls disk.zenixfs -l /stuff ; build/zenixfs-tool cat disk.zenixfs /stuff/file.txt
build/zenixfs-tool get disk.zenixfs -r /stuff ~/copy ; build/zenixfs-tool fsck disk.zenixfs
```
Commands: `mkfs info fsck ls stat cat put get mkdir rm rmdir mv ln` (options always after the image name; see the top of `zenixfs/tools/zenixfs-tool.c`).
**Stress test of the mount:** `make -C zenixfs fuse-stress` (a few seconds) or `ARGS="--heavy --rounds 3" make -C zenixfs fuse-stress` (about 4 minutes): thousands of small files, a directory with 15,000 entries, random reads/writes/truncates compared with an in-memory copy (alone and in four processes at once), renames, hard and symbolic links, a 120 MB file, nine kills of the filesystem process while four processes write (the volume must pass `fsck` each time), a full small volume (ENOSPC and recovery), and a final unmount/fsck/remount that compares every file. *Verified* 2026-10-22: 3 heavy rounds, 0 failures.

**Mount it as a folder** (needs fuse3): `make build/zenixfs-fuse`, then `build/zenixfs-fuse disk.zenixfs /mnt/point` and `fusermount3 -u /mnt/point`. It is single-threaded
and commits on close, `fsync`, when the cache fills and at unmount. `make fuse-test` copies trees through the mount, and kills the filesystem process with `kill -9` in the middle of a
big copy eight times: every image must still pass `fsck`. *Verified* on 2026-10-22 (fuse3 3.18.3). Speed through FUSE says little about ZenixFS itself.

## 0b. Recovery from damage (host tool, 2026-10-22)
A crash never damages a ZenixFS volume (the power-cut tests), but a bad disk, a bad cable or a bug can. `zenixfs-tool` has these recovery commands; they work
on image files and on a partition copied out to a file. Nothing here has been run on a real damaged disk, only on damage made on purpose in the lab.
```
zenixfs-tool fsck IMAGE                  find the damage (reports only)
zenixfs-tool salvage IMAGE OUTDIR        copy out everything that can still be read; if the tree is damaged it then carves the raw blocks
                                         (--old-copies also reads blocks the filesystem had replaced but not yet reused; --commit K reads K commits back)
zenixfs-tool repair IMAGE                rewrite a destroyed superblock, rebuild the free-space map, new inner tree nodes over the leaves, or the commit
                                         before if the newest is damaged; refuses what would guess, and then changes nothing
zenixfs-tool repair IMAGE --rollback K   go back K commits on request (past K = 1 its files' data may have been overwritten since: it warns)
zenixfs-tool rescue IMAGE NEW SIZE_MB    salvage + make a fresh clean image NEW from it (the way out when the tree itself is damaged)
```
How it works: *salvage* mounts without insisting on a good free-space map and walks the tree, skipping what cannot be read; a file whose data is not whole is
saved as `name.partial`. If anything failed, or the volume cannot be mounted at all, it *carves*: it ignores the superblock, the commit records and the upper tree, finds every
block on the volume that is a valid leaf (right magic, own block number, correct checksum), and rebuilds directories and files from the items in them. Files whose directory is
lost go to `lost+found/dir<N>` and `lost+found/file<N>`; a file whose inode is lost is saved as `name.nosize` (its length is unknown, the last block may have extra zeros).
Names that already exist in the output are never overwritten, so the carved files only fill the gaps of the walk.

What the corruption lab (`make -C zenixfs lab`) finds, on a generated tree of 1335 files, 3 levels (*verified* 2026-11-01; numbers from `corrupt-lab.py --recover`, seed 2026; "at its place" counts files whose content came back intact):
| damage to a copy of the volume | plain tools | after salvage | after repair |
|---|---|---|---|
| newest commit record bit-flipped or zeroed | mounts from the commit before (warns); its files are gone | all but those | clean, the same |
| the two newest destroyed | cannot mount, or read-only | **all** (carved) | refuses, changes nothing (`--rollback K` on request) |
| root block destroyed | the commit before, read-only | the same | clean, the same (older data not provable: it says so) |
| **an inner tree node destroyed** (each in turn: `--sweep`) | files under it unreadable | **all** (carved) | **clean, all: new nodes over the leaves** |
| **all 8 commit records destroyed** | cannot mount | **all** | refuses |
| **superblock destroyed** | cannot mount | **all** | **clean, all** |
| one or both copies of a free-space map page destroyed | cannot mount / warns | all | **clean, all** |
| one leaf destroyed (bit flips, zeros, garbage) | `fsck` finds it; `get` copies the rest and says what failed | all but what that leaf held (flagged `.partial`/`.nosize`, or the rest of its items carved) | refuses, changes nothing (or the commit before when the leaf is only the newest commit's); use salvage/rescue |
| ten leaves destroyed | most of the tree unreadable | most, the rest flagged | same |
Why the rows with "refuses": rule 3 of the format keeps one older commit whole at most. Further back the tree may check out while its files' data was reused: a repair that guessed could leave a wrong file with no warning. Numbers and reasons: docs/d34-zenixfs-root.md section 2.
**The one silent kind of error: bits flipped inside file data.** Only metadata is checksummed (the data checksums of the plan are reserved in the format but not built), so a flipped bit in a file's data
comes back unnoticed; every other kind of damage is either repaired or flagged. A destroyed leaf is not repaired in place: `rescue` makes a clean new image from what survives.
The recovery commands were run under AddressSanitizer on the lab and on 40 randomly damaged images (0 reports). `make test` runs the part of the lab that must always succeed.

## 1. Goal and the machine it is for
A filesystem that is **safe** (no check after a crash, no replay, silent damage is noticed), **fast on slow
hardware** and **small**: 68020/030 at 14-50 MHz, a few MB of RAM (cache = tens to hundreds of KB, no MMU),
PIO IDE at about 1-3 MB/s (estimate) or a CF card behind it (no seeks, slow small writes). It has the Unix
semantics Zenix needs and none of the Amiga limits (107-char names, 104 GB, mtime only).
ext2 stays for Linux compatibility. Amiga volumes (OFS/FFS/SFS/PFS3) come later as separate read-only drivers.

Design rule: **the disk is the bottleneck, not the CPU.** Spend CPU (a checksum, a hash, a sort) to save disk
accesses; never the other way round. Few, large, sequential transfers.

## 2. What we take from where (ideas only; no code is copied, Zenix is GPL-2.0 only)
| From | Idea we take |
|---|---|
| PFS3 | Atomic commit by switching one root; metadata clustered; the deleted-files directory; little CPU per block |
| SFS | Hash-table directories, many entries per block, extent B+tree, read-ahead cache, online defragmenter, always-free reserve |
| ext2 | Plain inode semantics: modes, owners, hard + symbolic links, 255-byte names |
| btrfs/ZFS | Copy-on-write tree, per-block checksum with own-address check, snapshots as a free by-product |
| LittleFS / F2FS | A COW design that fits in a few KB of RAM and survives power loss; flash-friendly writes |
PFS3 is 4-clause BSD (not GPL-compatible as code): ideas only. SFS source is GPL (version unclear): read, do not paste.

## 3. Decisions
**Z1. Copy-on-write, atomic commit, no journal.** Nothing live is overwritten. A change writes new blocks;
one small *commit record* then makes them current. A crash leaves the previous commit. No replay code, no
log space, no fsck needed for crash recovery. *Why not a journal (SFS style):* a journal writes metadata
twice and needs replay and reserved space; COW writes it once and PFS3 shows COW is fast enough on this class of machine.

**Z2. Everything is in one B+tree of blocks**, keyed `(object number, kind, key)`: inodes, directory entries,
extents, small-file data, symlink targets, extended attributes. One tree implementation = less code, less RAM, one
thing to test. Fan-out about 30-40 with 4 KB blocks, so 3 levels cover tens of thousands of files (estimate).

**Z3. Block size is chosen at mkfs: 1, 2 or 4 KB** (default 4 KB; 1 KB for floppies and tiny RAM disks). 32-bit
block numbers, so 4 TB at 1 KB, 16 TB at 4 KB. IDE transfers are made in multi-sector commands. 4 KB also
matches CF erase-page behaviour better than 512 B.

**Z4. Big-endian on disk.** The CPU's own order, no swapping, simple fields. (The Amiga handler later is easier too.)

**Z5. Names are opaque bytes**, 1-255, only NUL and `/` forbidden, case-sensitive. Zenix's convention is
UTF-8 (D28); AmigaOS's and older volumes' is Latin-1: both work, because names are bytes. The superblock records which one the volume uses (`charset`, a hint), and the operating system converts at the boundary when it differs from its own (mount option). The two can even be mixed on one volume; they are different byte strings. See the Latin-1 note in the research file.

**Z6. Directories are hashed.** A directory entry is a tree item with key `(dir, hash32(name), n)`; lookup is one
tree descent; no scan. `readdir` walks in key order and the cookie is the hash, so it stays valid while the
directory changes (a removal never moves another name: chains may have gaps, `zenixfs-format.md`). Every tree block read from the
disk is checked for its structure as well as its checksum (item count, offsets and sizes inside the block and at most the largest
item, node levels, children inside the data area), so a crafted image with good checksums fails with ECORRUPT instead of overflowing
a buffer (`make -C zenixfs test`: `crafted`, `readdir-delete`). Many small entries share a block (SFS idea, comes free from the tree). Hash: a cheap one
(FNV-style or a 32-bit multiply-rotate), fixed forever in the format.

**Z7. Files are extents** `(logical block, physical start, length)`, 32-bit each. Files under about 200 bytes live
**inline** in the tree item (saves a block and a seek; most of `/etc`, scripts, symlinks). Larger files: extents.
Data is also copy-on-write, written in the commit order below, with **delayed allocation** so a file written in
pieces is placed in one contiguous run. After a crash a file is entirely old or entirely new per commit; never
garbage inside a size the metadata claims.

*Runs of blocks (built 2026-12-27).* With `zenixfs_set_writen` (zfsd: `zdisk_writen`) a write that starts on a block and
holds two or more whole blocks goes straight from the caller's buffer to newly allocated neighbours, one disk request of up
to 64 KB (16 blocks where it replaces old ones), at once instead of at the commit; the tree still changes in the cache.
Nothing committed points at a new block, so a power cut there costs nothing, and the commit's first flush puts the data on
the disk before the record that names it. Such a block is not in the cache: changing it again before the commit takes a new
block and the old one is free after the commit. Parts of blocks, blocks already changed in the cache, a nearly full volume and a
cache half full of changes take the old way, block by block. A request that fails is answered `EIO` to the
writer and leaves the file as it was. A write over old blocks on a nearly full volume commits in its middle when the room runs
out, so the blocks it replaced are free again. An error halfway through a change of the extents (a bad block in the tree) stops
the volume from being written: before, the next commit could have made a used block free. Tests: `runs-full`, `readfail`, `runs`, `runcut` (every prefix and random subsets of the writes, on a small
volume whose free blocks go round several times; reuse of blocks before the commit makes it fail), `bigvol`, `bigpower`.

*A commit's blocks in one request (built 2026-12-27).* A program that writes a few KB at a time fills the cache block by
block, and those blocks are neighbours on the disk. With `zenixfs_set_gather` (zfsd: 32 KB, only with fast RAM) a commit
copies changed neighbours, data and tree alike, into that buffer and writes them in one request; all of it before the
commit's first flush, as when each went alone. 400 KB written 1000 bytes at a time with 48 cache blocks: 117 requests of 4 KB
blocks became 29 (`ztest gather`). With 32 MB of fast RAM free zfsd takes 256 cache blocks (1 MB of 4 KB ones) instead of 48 and
gathers 64 KB: 20 MB written 4 KB at a time in 446 requests and 41 commits, where the plain cache takes 1,337 and 223, and
block by block 5,789 (counted on the PC). On the PiStorm A1200 (2026-12-27) the plain cache with gathering took 11 s for it (16 s before), the big
cache 3.9 to 4.8 s. A request that fails there gives the volume up as any failed commit does.

**Z8. Free space = bitmap, windowed**, one bit per block, with a per-bitmap-block free count so the allocator
finds long runs without scanning. 4 GB at 4 KB = 128 KB of bitmap = 32 blocks, cached a few at a time. Blocks freed
in a transaction may be **reused only after the next commit is durable** (else a crash would revive a tree that points
to overwritten blocks). One generation of freed blocks is deliberately kept (see Z11).

**Z9. Commit procedure** (all dirty blocks are collected in RAM and written together):
1. write dirty data extents; 2. write dirty tree blocks, children before parents; 3. **flush the drive cache**
(ATA FLUSH CACHE; CF cards and modern IDE disks reorder writes, so the barrier is essential - check that Gayle-era
drives accept it, fall back to "wait" otherwise); 4. write the **commit record** (generation number, tree root,
bitmap root, checksum) into the next slot of a small ring of 8 slots at fixed places (spreads wear, and mount takes
the valid slot with the highest generation); 5. flush again. Until step 4 completes the old state is the truth.
Triggers: `sync`/`fsync`, a timer (about 5 s, adjustable), the dirty set reaching half the cache, unmount.
Because dirty blocks are bounded by the cache, commit never needs more RAM than it has.

**Z10. Integrity.** Every metadata block starts with: type, **its own block number** (catches misdirected writes),
generation, checksum. Checked on every read. Checksum = a cheap 32-bit sum over longwords (Fletcher/rotate-add
style), about 1k longwords per 4 KB block, far below the disk time; **not CRC32** unless measured to be cheap.
Data blocks are not checksummed (cost, and the extent map already protects structure); optional later per-file.

**Z11. Self-healing.** (a) Previous generation stays intact until the one after next commit, so a bad current root
is survived by mounting the older commit slot. (b) `mkfs` option `-m dup`: metadata blocks written twice at
different places (btrfs DUP), for CF/disks with bad sectors; off by default because it doubles metadata writes.
(c) `scrub` walks the tree in the background, verifies checksums and rebuilds a bad bitmap from the extents. (d) `fsck.zenixfs`
= verify tree, rebuild bitmap, count links; never needed after a plain crash.

**Z12. Never wedges when full.** About 2 % (at least 64 blocks) is reserved so `unlink` and `truncate` work on a
full disk (COW needs room to write the new tree before it can free the old). Normal users see ENOSPC earlier.

**Z13. Time and metadata.** Inode: mode, uid, gid, nlink, size (64-bit), mtime and ctime (64-bit seconds, Unix
epoch, so host tools and ext2 agree), 8 bits of Amiga flags (so a future AmigaOS handler can map the protection
bits). **No atime** (a read must never cause a write). Hard links = several directory items to one inode number.

**Z14. Deleted files and undo.** Because old generations exist, a cheap undo is possible: `mount -o keep=N` keeps the
last N commits' blocks unreclaimed (PFS3 "deldir" spirit, in space the user chooses). Snapshots (a named old root)
are the same mechanism. Later; not in the first format, but the format leaves room (a root list in the commit record).

**Z15. Defragmentation is online and restartable.** Copy an extent to a better place, switch the tree pointer in one
commit; can stop at any moment (SFS idea). Allocation prefers the old neighbourhood of a file to avoid fragmenting
in the first place. Later phase.

**Z16. RAM budget:** fixed at mount: cache size (default 128 KB, `-o cache=`), maximum one tree path pinned per
open file, no allocation proportional to the disk size. A mounted volume's own state is a few KB.

**Z17. "Changed since commit N" query (later, after the Zenix port; proposed, not built).** Every tree block records the commit that wrote it, and copy-on-write rewrites the whole
path to the root whenever something changes. So a walk that skips every block older than N visits only what changed: cost proportional to the changes, not to the size of the disk.
Use: an incremental `updatedb` for the FuzzyFind index (and backups, sync tools) without re-reading every directory on a slow disk. Fuzzy matching itself stays in the program, not in the filesystem.
Directories are in hash order, so a sorted listing needs a sort in the program (`ls` does this).

## 4. What is deliberately not in version 1
Compression, encryption, deduplication, quotas, data checksums, ACLs, atime, multiple devices, online grow
(shrink never), journal-style `fsync` fast path, snapshots UI. The format has a feature-flag word
(compat / read-only-compat / incompat, like ext2) so these can be added without breaking old volumes.

## 5. How we build and test it (the safe way)
1. **A host library first.** `zenixfs` as portable C (no Zenix calls; a `blockio` interface: read, write, flush) compiled on
   Linux against a disk-image file. The same source later goes into the Zenix fs server unchanged.
2. **Tools on the host:** `mkfs.zenixfs`, `fsck.zenixfs`, `zenixfs-dump` (print the tree), and a **FUSE mount** so ordinary Linux tools (fsstress,
   fsx, rsync, diff -r) can hammer it. Same approach as checking ext2 with the host's e2fsck.
3. **Power-cut test, deterministic:** record every write and flush of a test run; for each prefix (and for random subsets of writes inside a
   flush epoch, to model reordering) rebuild the image, mount it, run `fsck.zenixfs`, and compare the tree with a model of what must be there.
   This proves the commit order instead of hoping. Plus: flip random bits in metadata and check the damage is detected, never silently read.
4. **Benchmarks before claims:** one script (sequential read/write of a large file, create 1000 small files, `ls` of a big directory, `rm -r`,
   untar a tree) run on the same real hardware against Zenix ext2, and under AmigaOS against FFS/PFS3/SFS. Docs state only
   figures measured on a real Amiga with a real drive; the host/emulator figures are labelled as such.
5. **Fuzz** the mounted image (one fuzzer at a time on this PC, memory limits per the machine notes).

## 5b. What can and cannot be measured here (2026-10-22)
When this was written the only Amiga available was an A1200 with a PiStorm (an A1200 with a 68060 and a CompactFlash card, real hardware, has been used since 2026-11). On the PiStorm the "disk" is the Pi's SD card (about 17 MB/s) behind Emu68, and the CPU is a JIT, not a real 68030.
So **speed figures from it are not valid for real Amigas** and must never be quoted as such. What we can do:
- **Correctness and crash safety are fully testable** on the host: format, power-cut replay, bit-flip detection, fsck. This is where ZenixFS earns its name.
- **Counted costs instead of timings:** the library counts disk reads, writes, flushes, commits and cache hits (`zenixfs_get_stats`). Fewer, larger, sequential
  transfers can be shown by counts on the host; they are the same on every machine.
- **Design from known hardware costs**, with the numbers in section 6b labelled as estimates.
- **A benchmark tool that others can run** (small, one binary on the Zenix disk, prints a table) so people with real IDE/SCSI Amigas can send results;
  defaults get tuned from those, not from the PiStorm.
- On the PiStorm, only "does it work" and the CPU-bound case (fast media) are meaningful, and only labelled "PiStorm/Emu68".

## 6. Phases
- **Z-0 Spec (done):** write `docs/zenixfs-format.md` (every field, offsets, checksums, worked examples) from this plan; review it.
- **Z-1 Host library (done):** tree, inode, inline files, extents, bitmap, commit, mkfs, fsck, dump; unit tests; the power-cut tester.
- **Z-2 FUSE + stress** on the host; fix what the tests find.
- **Z-3 Zenix server (done):** after main has the multi-filesystem VFS (mount table, several servers). Runs beside ext2; boot from ZenixFS later. Measure on the A1200.
- **Z-4 Speed and safety extras:** hash directory tuning, read-ahead, defragmenter, scrub, dup metadata, keep=N / snapshots.
- **Z-5 AmigaOS handler** (read-only first) so the other half of a dual-boot machine can read Zenix disks (Latin-1 names, big-endian: easy).
  Notes (2026-10-22, an idea, not a plan): feasible as an ordinary AmigaDOS handler around the same library (big-endian and Latin-1 already match; RDB loading works like PFS3/SFS). The work is the AmigaDOS model
  (locks, record locks, notifications), Amiga comments and 1978/50 Hz times (protection bits already have 8 flag bits), and **case-insensitive names**: AmigaDOS ignores case, ZenixFS does not. If it is ever wanted, decide
  a volume flag "names compare ignoring case" (hash the folded name) while the format is still unreleased. The real gain would be one disk that Zenix and AmigaOS both read and write natively.

Dependencies on the other branches: VFS mount table (main), partition type id for RDB (here: DosType `ZEN\1`), `FS_*` message set in
`kernel/fsproto.h` already fits (open, read, write, readdir, rename, link, symlink, statfs, sync); add `FS_FSYNC`.

## 6b. Storage varies a lot (2026-10-22): design for the whole range
Amiga disks hang on very different hardware (from general knowledge, to be checked per machine): Gayle IDE (A600/A1200) and A4000 IDE with
a CF card or a disk, fast-ATA add-on cards and IDE-fixes, Zorro/accelerator SCSI (e.g. Blizzard SCSI kits, some with **DMA**), the A3000/A4000T on-board
SCSI, PCMCIA CF, and PiStorm's SD card (about 17 MB/s, measured elsewhere in the notes). Speed spans roughly 1 MB/s to 20 MB/s, and the bottleneck moves:
slow PIO IDE = the disk is the limit and the CPU is half idle; DMA SCSI or SD = the **CPU is the limit** and the disk waits.
So ZenixFS must not be tuned for one case:
- **Rule 1: low CPU per block everywhere.** Cheap checksum, no per-byte work on file data, copy as little as possible (messages pass pointers).
  Data checksums stay **off by default** until measured; with PIO they ride along with the copy, with DMA they cost real CPU time.
- **Rule 2: the filesystem asks the disk what it is.** Extend the disk protocol (`kernel/diskproto.h`; built so far: `DISK_FLUSH`, a capability bit for it and the largest transfer, see rule 5) with:
  `DISK_FLUSH` (ATA FLUSH CACHE / SCSI SYNCHRONIZE CACHE; essential for Z9, a driver that cannot flush says so), and capability fields in `diskinfo`: maximum sectors per
  command, scatter/gather or DMA yes/no, memory the device can reach (some DMA cards reach only certain RAM), required alignment, physical sector or erase size (CF/SD
  4 KB or more), "rotating" or "flash" (seeks matter or not), a rough speed class. The fs reads these at mount.
- **Rule 3: tuning follows the capabilities, the format does not.** The on-disk format is identical on every medium. What adapts at mount: block size default (flash with a large
  erase size -> 4 KB aligned), write batch size (as large as the device accepts in one command), read-ahead depth, commit interval, whether the allocator works hard for
  contiguous files (rotating disk: yes; flash: only alignment), and cache size. All overridable with mount options.
- **Rule 4: no hardware assumed in the filesystem code.** It speaks only the `blockio` interface (read, write, flush, info). Gayle, SCSI, SD, a RAM disk and the host's file image are all just
  drivers behind it; the same ZenixFS code is tested on the host image and on the real machines.
- **Rule 5: the flush barrier is the one thing we cannot fake.** If a device cannot flush, ZenixFS mounts it but says "no crash guarantee on this device" (like ext2 `nobarrier`).
  Built (2026-10-23): diskd sets `DISKCAP_FLUSH` only when a flush tried at start works (IDE FLUSH CACHE, A3000 SYNCHRONIZE CACHE, the SD
  driver); without it `zfsd` prints that a power cut may lose the last commits, or damage the volume if the disk reorders writes,
  and a commit's flushes are then only "everything sent" (the weaker guarantee).
  Test by really cutting power on each kind of device we claim to support, not only in the simulator.
- Measure each kind (Gayle+CF, Gayle+disk, SCSI with/without DMA, SD) with the same benchmark script and write the table; the defaults come from that table.

## 7. Decisions (2026-10-22)
1. **Name: ZenixFS.** Decided.
2. **Block size:** pros and cons were asked for; recommendation: `mkfs.zenixfs` picks by volume size (under 16 MB: 1 KB,
   under 256 MB: 2 KB, larger: 4 KB) and `-b` overrides. Reasons in the table below.
3. **Undo (`keep=N`, snapshots):** not in the first version. Reserve the room in the format now (root list in the commit
   record, feature flag); build it in phase Z-4, after the power-cut tests pass, because it changes when blocks may be reused.
4. **Data checksums:** reserve now, build later. A per-inode flag plus a feature flag; a directory flag is inherited by new
   files. The checksums are stored as tree items next to the extents (4 bytes per block). Decide the default after measuring on hardware.

| Block size | Good | Bad |
|---|---|---|
| 1 KB | Little waste with many small files; more blocks fit in a small cache | More IDE commands and more tree levels; worse on CF cards (writes smaller than the card's erase page); bigger bitmap |
| 2 KB | Middle | Middle |
| 4 KB | Fewest disk commands, shallowest tree, fastest large files, best match to CF cards | Wastes on average half a block per file (about 2 KB); fewer blocks in a small cache; one small change rewrites a bigger block |
Small files under about 200 bytes are stored inside the tree and do not use a block, so the waste only matters for files of a few hundred bytes to a few KB on a small volume.
