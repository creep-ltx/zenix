# D67: writing to USB sticks (D46 step U4, and exFAT writes)

Approved by the partner 2026-11-17 and again 2026-12-06 (docs/decisions.md, "Five approvals, building now", item 4:
"Writable USB, yes"). The partner's use: a 128 GB Corsair GTX stick formatted exFAT, in the PiStorm CM4's one USB 2.0
socket, to move files between Zenix and the PC. Revision 2, 2026-12-06, branch `usbwrite`, after two independent reviews of revision 1 (section 12). Each fact is marked
*verified* (a test checks it), *read* (from a source named next to it) or *proposed* (this note's choice). Microsoft's
public exFAT specification (2019) is the only source of the format; no other implementation's code was read.

## 1. In plain words

- **A stick can be written.** `mount usb0p1 /mnt` (or `mount usb0 /mnt`) on an exFAT or FAT stick is writable: copy
  files to it and from it, make and remove directories, rename, delete. Then `eject usb0` writes out everything, tells
  the stick to put its own cache on the flash, and says "usb0: everything is written; it is safe to remove".
- **When it stays read-only, and why it says so:** a stick whose write-protect switch is on (the stick says so when
  asked, SCSI MODE SENSE), and a volume that was pulled out without being ejected (exFAT's VolumeDirty, FAT's
  clean-shutdown bit) are mounted read-only with one plain line: "was not removed safely: mounted read-only. Check it
  on a PC (Windows: right-click the drive, Properties, Tools, Check; Linux: fsck.exfat), or mount with -o force". Zenix
  has no fsck for exFAT or FAT.
- **Nothing grows on a machine without USB:** the code that writes is in `/sbin/usbd` (not running without the
  controller), `/sbin/exfatd` (running only while an exFAT volume is mounted) and the new command `eject` (a file run
  when typed). The only resident change is the disk server's few lines that pass writes to usbd (section 8: measured).
- **FAT already writes** (D30): `fatd` writes FAT12/16/32 and keeps a crash order and a dirty mark. Nothing of it is
  duplicated: on a writable stick it simply is no longer told "read-only device" (D30's read-only mode stays for
  write-protected sticks and `-o ro`).

## 2. Decisions (proposed; the details delegated to the main session, which delegated them here)

1. **Writes go the way reads go (D46 3.5).** diskd copies the client's sectors into usbd's bounce buffer, posts
   `UR_WRITE`, and waits for `UR_DONE`; usbd sends the sectors from the bounce buffer. usbd still never touches a
   client's memory, diskd still never waits forever.
2. **One request at a time; the stick's cache flushed only when it has one.** `DISK_FLUSH` on a stick posts
   `UR_FLUSH`. usbd sends SYNCHRONIZE CACHE (10) only to a stick whose Caching mode page (08h, in the page-3Fh answer of
   MODE SENSE, SBC-3 6.4.5) says WCE = 1 (a write cache that holds data back); every other stick writes through and its
   flush is answered 0 at once. Many sticks hang or reset on SYNCHRONIZE CACHE, which is why Linux's sd driver sends it
   only on WCE = 1 (*read*: Linux's documented behaviour for USB storage, reported by a reviewer, not its code). A stick
   that answers it with ILLEGAL REQUEST, a time-out or a broken transport is taken as having nothing to flush from
   then on, said once. Writable sticks report `DISKCAP_FLUSH | DISKCAP_FLASH` (a write a write-through stick has
   acknowledged is on its flash).
3. **Write-protect is asked once, at the start, and believed when a write is refused.** MODE SENSE (6) with the page
   code 3Fh and 192 bytes (the form most sticks answer, *read*: SPC-4 6.11 and USB mass-storage practice), then page 00h
   with 4 bytes if that fails; the header's WP bit (byte 2, bit 7, SBC-3 6.4.1). No answer at all: taken as writable and
   said. A write the stick refuses with DATA PROTECT (sense key 7) makes usbd take the stick as write-protected from
   then on (said once), and the write answers `-EROFS`.
4. **exFAT is written by exfatd itself**, not a new server: one program per filesystem, as every other. The read
   path stays as D47 built it.
5. **Crash order (D30's idea, with exFAT's own allocation):** data, then the allocation bitmap (a cluster marked
   used), then the FAT (links to it), then the directory entry that points to them; a cluster goes free in the bitmap
   only after the entry (or the root's FAT link) that named it is on the disk. In exFAT the bitmap, not the FAT, says
   what is free, so a FAT link must never reach the disk before the bit that makes its cluster used (the root
   directory's length is its chain). A disk flush between the kinds, skipped when a kind wrote nothing. The worst a
   power cut leaves on a disk that keeps the order of its flushed writes: clusters marked used that no file names
   (lost space), or a file shorter than its clusters; never another file's data in a file. Flash sticks promise no
   order inside an unflushed batch; that is said in 11a.
6. **The dirty mark is exFAT's own VolumeDirty** (spec 3.1.13.2): set in the main boot sector (and flushed) before the
   first change, cleared at the clean moment: 5 s after the last commit, at `sync`, at `umount` (fatd's times). The
   boot sector is written only for this: bytes 106-107 (VolumeFlags) and 112 (PercentInUse) are outside the boot
   checksum (spec 3.4), so a torn write of that sector leaves the checksum right; the backup boot region is never
   written (its VolumeFlags may be stale, spec 3.1.13).
7. **A volume found dirty, or with MediaFailure set, is mounted read-only** with the line of section 1; `-o force`
   mounts it writable, but a VolumeDirty someone else left is **never cleared** (spec 3.1.13.2: it is the PC's only
   sign that a check is due): such a mount keeps it set at every clean moment and at umount, and says so ("still
   marked for a check"). A volume with two FATs (TexFAT) is read-only on Zenix (said): its transactions are not
   implemented. **A write that fails** (`EIO`, `EROFS` from a stick found write-protected, `ESTALE`) turns the mount
   read-only for changes from then on (said once): the dirty mark stays, every later change answers `EIO`, the cache
   is not written again in a loop, and umount and `eject` report it (eject never says "safe" then).
8. **New files are contiguous while they can be** (NoFatChain, spec 7.6.2): a file grows into the cluster after its
   last one when the bitmap says it is free; only when it cannot is the file turned into a FAT chain (the FAT entries
   of its clusters written first, then the link). So a file copied onto a fresh stick needs no FAT at all, as Windows
   writes them.
9. **The up-case table is read, never written, and only for names that need it:** a new name's NameHash (spec 7.6.4)
   is computed over the name up-cased by the volume's own table, so Windows finds the file by its hash. An ASCII name
   uses the table's mandatory first 128 entries, fixed by the spec (Table 24): nothing is read. A name with other
   characters walks the table once, through the file window, as the spec stores it (7.2.5: compressed, FFFFh and a
   count standing for that many characters that map to themselves; 5,836 bytes in the table mkfs.exfat and Windows
   write), mapping just that name's characters; a character past the table's end maps to itself. Lookups keep D47's
   folding (u16_fold).
10. **Names a PC cannot open are refused** (`EINVAL`): the characters exFAT forbids (spec 7.7.3: U+0000-U+001F, `"`,
    `*`, `/`, `:`, `<`, `>`, `?`, `\`, `|`), a trailing dot or space (Windows strips them: the file could not be
    reached there; fatd's rule), Windows' reserved device names (CON, PRN, AUX, NUL, COM1-COM9, LPT1-LPT9, in any case,
    alone or before a dot), half a surrogate pair, more than 255 UTF-16 units. A name over 63 bytes of UTF-8 can be made (from a program
    with the whole name) and is listed in its `~` form, as D47 lists one.
11. **Times are written as UTC with the offset marked valid** (UtcOffset 80h: "UTC+0", spec 7.4.10): create,
    modified and accessed at creation, modified at each write, nothing at a read; the 10 ms fields of create and
    modified (0-199) carry the odd second; years clamped to 1980-2107.
12. **Unix meaning is fatd's:** owners and modes from the mount; the read-only attribute is the only mode bit on the
    disk (`chmod a-w` sets it, `u+w` clears it); `chown` to anyone else, `ln`, `ln -s` answer `EPERM`; new files get
    the Archive attribute.
13. **Safe removal is a command, `eject`**, not a change to umount: `eject [DEVICE]` (default `usb0`) unmounts every
    mount on DEVICE and its partitions, flushes the device, and says it is safe to remove it only when every step
    succeeded. umount stays as Unix's.
14. **One deadline a request, set by diskd.** diskd writes the moment its wait ends (`sys_ticks`, the clock both
    share) into the request's unused `a`; usbd caps every wait inside the request (each bulk stage, each control
    transfer of a reset recovery, REQUEST SENSE) by it, starts no try past it, and answers a request already past it
    `-ETIMEDOUT` without touching the stick. diskd waits for the deadline plus 1 s. An old diskd sends 0: usbd keeps
    D46's limits.
15. **A request that ran out of time does not drop the stick** (D46 dropped it: harmless for reads, fatal for a mount
    that holds unwritten changes). diskd answers `-EIO`, keeps the generation (mounts stay valid), and posts nothing
    more, never touching the bounce buffer, until the late `UR_DONE` of that request arrives (at most 3 s more, the
    deadline making it short); then the stick serves again. Only a stick that really went (`UR_DEL`, a failed post)
    makes its mounts stale.
16. **A mount kept across a restart of diskd is stale, not taken over** (D46 3.5.5 let the first stick told take it
    over: two sticks cannot be told apart, and a writable mount would write its cached sectors onto the other one).

## 3. usbd: SCSI writes (`usb/core.c`, `usb/usbd.c`)

- **`bot()` learns the data-out direction:** the CBW's flags 00h, the data stage `xc_bulk` on the OUT endpoint from
  the bounce buffer; a stall in it clears the OUT endpoint's halt on both sides (BOT 6.7.3) and the CSW is read; the
  residue taken off. Everything else of `bot()` stays.
- **`msc_write(lba, n, deadline)`:** WRITE (10) (2Ah, the 10-byte CDB as READ (10)'s), at most 128 sectors, data
  already in the bounce buffer (REQUEST SENSE's answer, which lands there too, is kept off the sectors). A good status
  with a residue means the write did not happen: tried again. After a failure the sense decides: DATA PROTECT (7):
  `-EROFS`, the stick write-protected from then on; ILLEGAL REQUEST (5): `-EIO` at once; UNIT ATTENTION (6) and NOT
  READY (2): tried again after 20 ms; else tried again, up to three tries, never past the deadline. The status stage
  of a write may wait up to 10 s (sticks pause for their own housekeeping; capped by the deadline).
- **`msc_sync()`:** only for a stick with WCE = 1 (decision 2): SYNCHRONIZE CACHE (10) (35h, the whole medium), its
  status waited for up to the deadline. ILLEGAL REQUEST, a time-out or a broken transport: `d->nosync`, said once, 0.
- **`msc_start()`** asks MODE SENSE (2.3) after READ CAPACITY: the WP bit, and the Caching page's WCE when the
  page-3Fh answer carries page 08h. A stick that chokes on page 3Fh (a broken transport: reset recovery) is taken as
  writable and write-through and asked nothing more; its start goes on (so a stick that reads today still reads).
- **A stick found write-protected mid-mount** is told again with `UR_ADD` and the bit `UR_REFRESH` 2 in `result`
  ("the same stick, its flags changed"): diskd keeps the generation and only changes the caps (an old diskd takes it
  as a new stick: D46's behaviour).
- **Errors** reach diskd as they are: `-EIO`, `-EROFS`, `-ENODEV` (pulled out), `-EINVAL`, `-ETIMEDOUT` (the deadline).
- **Records:** `UR_WRITE` 2 (lba, count: the sectors are in the bounce buffer) and `UR_FLUSH` 3 answered with
  `UR_DONE`. `UR_ADD`'s `result`, unused until now (0), carries `UR_WRITABLE` 1 when the stick may be written: an old
  diskd ignores it (the stick stays read-only to it), an old usbd sends 0 (read-only to a new diskd). Nothing else of
  `struct urec` changes.
- **lsusb** shows "write-protected" for a stick that is (`struct usbdevinfo` grows by `u32 flags` at its end, bit 0
  `USBDEV_WP`; its first size stays 68).

## 4. diskd (`user/diskd.c`)

- `DISK_WRITE` on a stick: the range and the stale-mount checks of a read, the overlap rule of every other write
  (`blocked`), `-EROFS` when the stick is not writable; then the copy into the bounce buffer, `UR_WRITE` with its
  deadline (decision 14), and the wait for its `UR_DONE`: 5 s a read, 12 s a write, 20 s a flush, plus 1 s. A wait
  that runs out: decision 15. `DISK_FLUSH` on a stick: `UR_FLUSH` (D46's diskd answered 0 for every device but the
  IDE disk: that line changes), `-ESTALE` for a stale mount, 0 on a read-only stick.
- **The bounce buffer after usbd's end** (D46 risk 8): with writes diskd copies into usbd's DMA memory, which the
  kernel frees after usbd ends. So just before the copy diskd checks that usbd is the same live process: the port
  `usb` still names its port and a post of nothing into usbd's window is taken (it fails once usbd has ended). The
  time between that check and the copy is a few instructions in diskd, against an end that needs usbd's death, the
  quiesce and the reap; the full answer (the kernel keeping a claim's DMA memory until diskd lets go) came with DESIGN
  D69 11b: `DRV_HOLD`.
- **diskd waits, the other disks wait with it** (as for every request: diskd answers one at a time): a write to a
  slow stick holds an IDE request for its time. Said in 11a; a diskd that parks a stick's request and serves the
  others meanwhile is later work.
- A writable stick's devices: `caps = DISKCAP_FLUSH | DISKCAP_FLASH`; a write-protected one's `DISKCAP_RO`, as today.
- One function for the three (`usb_rw`), so the resident growth is small (section 8).

## 5. exfatd writes (`user/exfatd.c`)

### 5.1 The cache and the order

One cache of 24 sectors (12 KB) for bitmap, FAT, directory and partial data sectors, each with a kind and a dirty
flag, replaces D47's 16-sector read cache; the 16-sector file window stays for reads (dropped whenever a write touches
its sectors; a read first writes out the dirty data sectors in its range). Evicting a dirty sector first writes what
must precede it (its kind's predecessors, section 2.5). Whole sectors of file data go straight from the caller's buffer
to the disk (a contiguous run as one request, at most the device's largest), as fatd does.

**The commit** (3 s after the first change, at `sync`, at `umount`, as fatd): data, flush, bitmap, flush, FAT, flush,
directories, flush (a flush skipped when nothing was written since the last); then the frees waiting are applied to
the cached bitmap (their entries are on the disk now), to be written by the next commit or the clean moment. The
frees wait as (first cluster, clusters, NoFatChain), at most 16 (then a commit inside the request, fatd's rule), and
a chain is followed for at most its count: exFAT leaves the FAT entries of freed clusters as they are, so nothing
else bounds it, and a NoFatChain stream's FAT entries are never followed. Zeroed directory clusters are data written
straight, in the device's largest pieces (a 32 MB cluster is 65,536 sectors: mkdir on such a volume writes 32 MB).
**The clean moment** (5 s after the last commit, `sync`, `umount`): the waiting bitmap sectors written, flush, then
PercentInUse (floor of 100 x used / ClusterCount, FFh when the count is not known) and VolumeDirty cleared (unless
decision 7 keeps it) in the main boot sector, flush. A server restarted after a crash finds its own VolumeDirty and
mounts read-only, as fatd does; the kernel's old handles answer `ESTALE` until closed (fatd's rule).

### 5.2 Allocation

The allocation bitmap (spec 7.1) is read and written a sector at a time through the cache; nothing of it is kept
whole. A free cluster is looked for from a hint (the last one given + 1; for a growing file the cluster after its
last), wrapping once; when none is free and frees are waiting, a commit is made and the search tried again, then
`ENOSPC`. The free count (D47's first `df` count) is kept up to date once known. A file's growth: the cluster after its
last if free (NoFatChain stays), else any free cluster: a NoFatChain file is turned into a FAT chain (its entries
written, the last pointing to the new one, which gets FFFFFFFFh), a chained one gets a link. A new empty file has no
cluster (FirstCluster 0, DataLength 0, AllocationPossible 1).

### 5.3 Entry sets

- **Create:** the name checked (2.10) and up-cased for its hash (2.9); room for 2 + ceil(len / 15) entries found in
  the directory (a run of unused entries, type below 80h, or the end of the directory, type 00h), **placed inside one
  sector when it has at most 16 entries** (names up to 210 units; a run that would cross a sector starts at the next
  one; entries skipped past the end marker are written as unused entries, 05h, so no end marker lies before the set):
  creating it and every later update (sizes, times, attributes and the checksum) is a one-sector write, so a power cut
  cannot tear it. A longer set has its File and Stream entries in one sector, and is written with its File entry
  unused (05h) until the rest is on the disk, then put in use: a cut in between leaves in-use name entries without
  their File entry, which a PC's check removes, never a set whose checksum is wrong. A directory without room grows by one zeroed cluster (5.5). The set is File (85h, attributes, times), Stream (C0h: flags 01h, or
  03h with NoFatChain; NameLength, NameHash, ValidDataLength, FirstCluster, DataLength) and the names (C1h), its
  SetChecksum computed over all of it (spec 6.3.3).
- **Update** (a write's new size, a chain made, chmod, utimes): the set read whole through its directory's stream
  (up to three sectors, across clusters), its fields set, its checksum computed again, the sectors of its File and
  Stream entries marked dirty. An open file's slot keeps its directory's stream and the set's place (a stale copy of
  that stream stays right for the set: clusters a directory already had never move).
- **Delete:** every entry of the set gets its InUse bit cleared (85h -> 05h, C0h -> 40h, C1h -> 41h; spec 6.2.1.4), so
  the directory needs no compaction and the end marker stays where it is. The clusters are freed after (2.5). Files
  of 4 GB or more (never opened, D47) can be deleted and renamed: their clusters counted from the 64-bit length. A set
  with a benign secondary entry that allocates clusters (a vendor allocation, E1h) is not changed (`EOPNOTSUPP`): its
  clusters would be lost; Windows writes none.
- **Rename:** a new set in the target directory written and committed first, then the old one deleted (a power cut
  between them leaves both names on the same clusters: `fsck.exfat` on a PC settles it; D30's rule). **The same file
  in another case** (`mv readme README`: the target found is the source itself): its name entries, NameHash and
  checksum rewritten in place, nothing deleted. Over an existing file (or an empty directory over an empty directory):
  the target's set is rewritten in place (its name has the same length: it is the same name up to case) with the
  source's stream, then the source deleted; the target's old clusters freed after, or kept until the last close when
  it is open (fatd's orphans). A directory cannot be moved into
  itself (the target's path is walked and compared with the source's place). exFAT has no `..` entries, so a moved
  directory needs nothing else. A set with secondary entries beyond its names (vendor entries, spec 7.8, 7.9) keeps
  them when renamed (at most 32 entries a set; more: `EOPNOTSUPP`). A set with an unknown critical secondary entry
  (K_ODD, spec 8.2) cannot be changed: `EOPNOTSUPP`.
- **Unlink of an open file** keeps its clusters until the last close (fatd's orphans).
- **Open slots follow their sets** (fatd's rules): a slot has `orphan` (its name is gone) and `stale` (opened before a
  restart) and neither is ever found by place; a rename moves the source's slot to the new place, a file's and a
  directory's alike; the target's slot becomes an orphan. Every stream that changes (growth, a chain made) is changed
  through one function that updates every slot holding that object and the root's stream, and a request re-reads
  its directory's set after it allocated; no walk keeps a copy across an allocation.
- **A listing resumed inside a set** (a cookie from before a rename put a longer set over it) passes in-use secondary
  entries to the next File entry without calling it damage.

### 5.4 Files

- **Write:** past the valid data length the gap is written as zeros first (spec 7.6.5: bytes past it read as zeros;
  they must be zeros once inside it); then the data; ValidDataLength and DataLength follow the end written; the
  entry updated (size, LastModified, Archive). Files stop at 4 GB - 1 byte (`EFBIG`), the system's 32-bit offsets.
- **`O_TRUNC`:** the entry first (FirstCluster 0, lengths 0, NoFatChain off), its clusters freed after.
- A file of 4 GB or more is still never opened (D47).

### 5.5 Directories

- **mkdir:** one cluster, zeroed (data, written and flushed before the set that names it), as a contiguous stream: DataLength = ValidDataLength = the cluster size; attributes
  10h. exFAT directories have no `.` and `..` entries.
- **Growth:** one zeroed cluster at the end, after the last if free, else as a chain (as a file's); the directory's
  DataLength and ValidDataLength in its parent's set follow; the root (no set) only gets its chain longer. Open slots
  of the directory get the new length. At most 256 MB (the format's limit): then `ENOSPC`.
- **rmdir:** only an empty directory (no File set in use in it); the set deleted, its clusters freed after.

### 5.6 What exfatd writes, all of it

The main boot sector's VolumeFlags and PercentInUse; the active FAT's entries of files and directories it changes;
the allocation bitmap; directory entry sets; file data. Never: the backup boot region, the up-case table, the volume
label, the GUID, the bitmap's and the up-case table's own entries, the second FAT, any entry it did not make or change.

- Everything exfatd keeps for a request (two entry sets of up to 32 entries, two UTF-16 names, a path) is static: its
  8 KB stack holds only small frames.

## 6. fatd on sticks

Nothing new: a writable stick reports `DISKCAP_FLUSH`, so fatd mounts it writable (D30), with its crash order, its
dirty mark in FAT[1], read-only and its line for a volume left dirty (`-o force` to take it over). A write-protected
stick reports `DISKCAP_RO`: D30's read-only mode, as today.

## 7. mount, eject

- **mount:** `-o rw` is allowed for exFAT (the default on a writable device, as FAT's); refused on a read-only device
  for both (`-o ro` is not needed there). A write-protected stick is said: "mount: usb0p1 is write-protected: mounted
  read-only".
- **`eject [DEVICE]`** (`/bin/eject`, package disktools beside umount; root, as umount): DEVICE (default `usb0`) and
  its partitions (`usb0p1`...) are looked up in the mount table; each mount is first synced (`sync` on its directory:
  the server's commit and clean moment, whose failure is reported) and then unmounted, then the device is flushed
  (`DISK_FLUSH`). Only when every step succeeded does it say "usb0: everything is written; it is safe to remove" (in
  the `ok` colour of D64 when colour is on); otherwise what failed ("eject: /mnt: busy", "eject: usb0p1: could not be
  written", exit 1) and nothing is called safe. The device that holds `/` is refused ("holds the system"). A device
  with nothing mounted is flushed and said safe. Nothing stops a new mount after it (said in its page). `--help`,
  `--version`, the one-system rules. Also for a CF card or any other disk. (Not done: START STOP UNIT to the stick,
  `eject cd0` opening the tray.)

## 8. Memory on the stock A1200 (proposed: measured when built)

Resident and grown: only diskd (in the kernel image): the write branch and the flush branch through one function.
Not resident: usbd (stops at once without the xHCI, D46), exfatd (only while mounted: about +10 KB of code, +4 KB of
cache, measured in section 12), eject (a file). The free memory with one login on the stock config is measured by the
same method before and after (`free` in FS-UAE, the stock A1200: 2 MB chip, no fast RAM), and written here.

## 9. Interfaces (frozen, claims)

`UR_WRITE` 2, `UR_FLUSH` 3, `UR_ADD`'s `result` bit `UR_WRITABLE` 1 (all at the end of D46's kinds; no field moves);
`struct usbdevinfo`'s `flags` at its end, `USBDEV_WP` 1; the command `eject` and its options; exfatd's `-o rw` and
`-o force`. No system call, no new message type, no struct field moves. Written in docs/claims.md and
docs/frozen-interfaces.md. **Updates (D22 amendment 3):** no file moves between packages; `eject` is a new file in
disktools; diskd is in the kernel image, usbd in `usb`, exfatd in disktools: one `zpkg -Syu`, one restart.

## 10. Tests

- **`tools/usb-host-test.c`** (host, ASan + UBSan; the model of the xHCI and a stick, `tools/xhci-model.h`, grows
  WRITE (10) with its data stage, SYNCHRONIZE CACHE, MODE SENSE and their misbehaviours): writes of 1-128 sectors read
  back and compared with the image file; a write-protected stick (WP bit) listed so, a write refused with DATA
  PROTECT then -EROFS at once; a stick without SYNCHRONIZE CACHE (said once, 0); without MODE SENSE (taken as
  writable); a write whose data stage stalls (recovered, the toggles agree after); a write failing once (repeated, the
  right bytes), failing always (-EIO, said); pulled in the middle of a write (-ENODEV at once).
- **`tools/disk-host-test.sh`** (diskd with its usbd stub): a writable stick's caps (FLUSH, FLASH); a write through
  usb0p1 lands in the stick's image at the partition's place; `DISK_FLUSH` reaches the stub; a write-protected stick
  refuses writes (-EROFS); the overlap rule; a server that stops answering a write: -EIO after the wait.
- **`tools/exfat-host-test.py`** (exfatd on the PC, ASan + UBSan, against `mkfs.exfat` volumes, every volume checked
  afterwards with `fsck.exfat -n` and read back by an independent reader in Python written from the spec, and by `7z`
  where installed): create, write in odd pieces, extend, overwrite, truncate, delete, rename in and across directories
  and over a file, mkdir, rmdir, deep trees, 300 files in a directory (it grows), names in Swedish, Greek, Cyrillic,
  Japanese (the hash from the volume's up-case table), long names, contiguous files staying NoFatChain, fragmented free
  space forcing chains, a full volume (`ENOSPC`, then space freed and used), VolumeDirty set while changes wait and
  clear after umount, a dirty volume mounted read-only and `-o force`, PercentInUse; 512-byte and 32 MB clusters,
  4096-byte sectors; a case-only rename; rename and unlink of open files and directories (their slots, their
  numbers); an open directory filled until it grows and turns into a chain, then created in by its number and listed;
  a listing with small buffers while files are renamed; **power cuts after every Nth sector written** through a sequence of changes: every cut volume
  passes `fsck.exfat -n` or shows only what section 2.5 allows (lost clusters, VolumeDirty set), and every file that
  was committed before the cut reads back right; and the same cuts in **reordering mode** (`HOSTDISK_REORDER=seed`:
  the writes since the last flush are held, and at the cut a random part of them lands, multi-sector writes torn at a
  random sector), which catches a missing or misplaced flush that an in-order cut never would.
- **`tools/exfat-test.sh`** (FS-UAE, the A1200 with 4 MB fast RAM, an exFAT partition on the IDE card, as D47's):
  now written to as well: files copied in and out, compared by SHA-256 on the PC, `mkdir`, `rm`, `mv`, `eject ide0p1`
  says safe; afterwards `fsck.exfat -n` clean on the PC; `-o ro` still refuses changes. No emulator has USB, so the
  stick path is the host tests' (D46 6.1).
- **Not testable here and asked of the partner before the real stick** (a reviewer's point: every checker here comes
  from the same reading of the spec or from exfatprogs, which is more lenient than Windows): an exFAT image made by
  Windows (a 256 MB VHD with a few non-ASCII names), written by exfat-host-test's workload here, then `chkdsk X:`
  (without /f) on Windows.
- Regressions: usb-host-test, usb-test, disk-host-test, exfat-host-test, exfat-test, fat-host-test, fat-test,
  mounttest, cmds2-test, mmu-test, zup-host-test, zpkg-test, cd-test, disktools; the stock-A1200 free-memory
  measurement (section 8).

## 11. What only the real stick can show

On the PiStorm A1200 with the partner's stick (a scratch copy of its files first: D46 7.5 warns sticks are quirky):

1. `lsusb -v`: "writable"; dmesg: MODE SENSE's answer, whether SYNCHRONIZE CACHE is known.
2. `mount usb0p1 /mnt`, `cp` a few files of different sizes there, `eject usb0`; on the PC, the files' SHA-256 and
   Windows' "Check" (or `fsck.exfat -n`): clean, no "scan and fix" prompt.
3. Files written on the PC since read back on Zenix; a file overwritten on Zenix; a big copy's time (`time cp`).
4. The write-protect switch, if the stick has one (the GTX has none: then a card reader with an SD card's switch).
5. A stick pulled without `eject` after a write: the next mount says "not removed safely: mounted read-only"; Windows
   offers to scan it.

## 11a. Limits (also in docs/limits.md)

One stick, one request at a time, 64 KB a request, polled (D46); while diskd waits for a slow stick (up to 13 s a
write, 21 s a flush) every other disk's request waits too. The bounce buffer's last risk (4), a usbd that ends in the
few instructions between diskd's check and its copy, is closed since DESIGN D69 11b (`DRV_HOLD`: the block becomes
diskd's instead of being freed). A write-through stick reports `DISKCAP_FLUSH`: what it
acknowledged is on its flash (*read*: what write-through means), not checked here. Flash sticks may reorder or tear
writes inside one flushed batch across a power cut; the crash order holds only where the medium keeps it. exFAT: files under 4 GB; TexFAT volumes read-only;
names folded for lookups in Latin, Greek and Cyrillic only (a new name that differs from an existing one only in the
case of another script's letters is a second file, which Windows would refuse); a directory entry set across two
sectors is written as two sectors (a power cut between them leaves a set whose checksum is wrong: never followed by
Zenix, removed by a PC's check). No fsck for exFAT or FAT on Zenix.

## 12. As built, sizes and the reviews

**Built 2026-12-06 on branch `usbwrite`.** Files: `usb/core.c` (`bot_dir`, `msc_write`, `msc_sync`, MODE SENSE in
`msc_start`), `usb/usbd.c` (`UR_WRITE`, `UR_FLUSH`, the deadline, `UR_REFRESH`), `usb/xhci-core.c` and `usb/xhci.h`
(`to_bulk`, `deadline`), `usb/usb.h`, `usb/usbproto.h` and `user/lsusb.c` (`flags`, "write-protected"),
`kernel/diskproto.h`, `user/diskd.c` (`usb_rw`, `usb_wait`, the stale sentinel at a restart, `scanbuf`),
`user/exfatd.c` (the writes), `user/fattime.h` (fatd's date conversion, now shared), `user/fatd.c` and
`user/mount.c` (`FS_HEALTH`, `kernel/fsproto.h`'s `FSH_DIRTY`, `FSH_WPROT`), `user/eject.c`; tests
`tools/exfat-write-test.py`, `tools/exfat-check.py`, `tools/host/hostdisk.c` (`HOSTDISK_REORDER`, `HOSTDISK_NOFLUSH`),
`tools/host/fsd-host.c` (`lsino`), `tools/xhci-model.h` and `tools/usb-host-test.c`, `tools/host/diskd-host.c` and
`tools/disk-host-test.sh` (which had not built since D60 stage 3: the D60 peer helpers are stubbed now),
`tools/exfat-host-test.*` (the reading tests mount `-o ro`), `tools/exfat-test.sh`.

**Where the code differs from sections 2-7:** the commit applies the frees and writes their bitmap sectors at once (one
more flush, skipped when nothing was freed), rather than leaving them for the next commit; a stray in-use secondary
entry is passed over in every listing, not only a resumed one; two neighbouring dirty directory sectors are written as
one request; diskd checks only the post of nothing before the copy (the port lookup was dropped for size).

**Sizes (`m68k-elf-size`, `.zx` on the disk):** exfatd 21,488 -> 39,884 bytes (text 19,529 -> 35,183, bss 9,422 ->
22,808: three 1 KB entry-set buffers, the 64 slots grown with each set's directory stream, the pending frees); a
mount's RAM about 85 KB (program 40 KB, bss 22 KB, 24-sector cache 12 KB, window 8 KB, stack 8 KB). usbd 23,112 ->
25,284; lsusb 9,012 -> 9,084; mount 14,316 -> 14,768; fatd 29,432 -> 29,480; eject (new) 8,636. **Resident:** the
built-in diskd's text +307 bytes and its bss -504 (add_rdb's 4.5 KB table and add_mbr's sector now share one buffer:
they are never used at once), diskd.zx 13,732 -> 14,100, kernel.bin 238,052 -> 238,420 (`tools/ksize-budget`: embed
51,000 -> 51,400, TOTAL 238,100 -> 238,500). **Free memory on the stock A1200** (FS-UAE, 2 MB chip, no fast RAM, one
login, `free` at the same point of the same script): **1,354 KB before, 1,354 KB after.** Nothing else resident
changes: usbd stops at once without the controller, exfatd runs only while an exFAT volume is mounted, eject is a file.

**Tests as run:** usb-host-test (the model stick: writes of 1-128 sectors compared with the image, WP, DATA PROTECT,
WCE and flushes, a stick refusing page 3Fh, no MODE SENSE, a flush of 6 s, writes failing once and always, data
stalls with the toggles checked, a pull mid-write, deadlines ending a write and a read), disk-host-test (a writable
stick's caps, writes landing at the partition's place, flushes, -EROFS from the server, the raw-writer refusal, a
late answer waited for, an ended server, an old usbd read-only), exfat-host-test (D47's reading tests under `-o ro`,
then exfat-write-test: 53 checks, power cuts at every 7th sector by default; once at every sector of the 266-sector
workload, in order and reordered, all clean; with the disk flush turned off the reordering mode found 68 bad cuts of 123), exfat-test in
FS-UAE, and the regression list of section 10.

**What only the real stick can show** is section 11; the Windows check the reviews asked for (an image Windows made,
written here, `chkdsk` on Windows) is a question for the partner.

**The code review (one, on the build, 2026-12-06; taken):** a late answer taken between two requests was dropped and
wedged the stick (now cleared whenever it comes; a test delivers one there); the deadline cut the reset recovery short
(the recovery has 3 s of its own; the test checks the reset and a first-try write after); a new set crossing two
sectors could be torn by a cut (sets of up to 16 entries never cross now; longer ones go in use last; the cut workload
grew to 266 sectors with such sets, O_TRUNC, a rename over a file, a chain made and a directory grown, every sector cut
in order and reordered: clean); a create through a directory removed while open (refused: `ENOENT`); a stale stick
mount's flush (`ESTALE`); a mount from the backup boot region (read-only unless `-o force`); `-o force` over media
failures alone set no dirty mark; the up-case table and the bitmap read as contiguous when their first FAT entry is
free (a writer that gave them no chain: unverified on a Windows volume); a failed O_TRUNC leaves the slot as it was;
a test that could not fail (the full volume) fixed. Left as said: `HOSTDISK_REORDER` with `HOSTDISK_BE` (no test
uses both); the rename exemption in the cut test covers every rename of the workload.

**The reviews (two independent, on revision 1, 2026-12-06; taken into revision 2):** the first: the timeouts did
not nest (a deadline from diskd now caps every wait); SYNCHRONIZE CACHE only on WCE (Linux's practice); the bounce
buffer after usbd's end (the liveness check; the kernel-side reservation left to the main session, 11a); the bitmap
before the FAT; zeroed directory clusters as data; File and Stream in one sector; sets up to three sectors through the
chain; `-o force` keeping someone else's VolumeDirty; a failed write turning the mount read-only and eject not
saying safe; a swapped stick after a diskd restart (the mount stale now); the compressed up-case table; sense-driven
retries and a 10 s status for writes; eject's checks and the root refused; case-only rename, rename over an open
target or an empty directory, vendor allocations refused; files of 4 GB or more removable; Windows' device names;
the bitmap's chain and its spare bits; PercentInUse's formula; stack use in static buffers. Left: START STOP UNIT and
`eject cd0`'s tray, an "ejected" state in diskd, the iSerialNumber in `UR_ADD`, ftruncate (Zenix has none). The
second: a case-only rename that would have deleted the file; slots keyed by place going stale (orphan and stale
flags, slots moved on rename, `stream_changed`); stream copies stale after a growth or a conversion; frees of
NoFatChain streams bounded by their count; the bounce buffer (as the first); timeouts (as the first); one slow write
ending a mount for good (the stick kept, the late answer waited for); a swapped stick (as the first); diskd serving
nothing while it waits (said in 11a; flushes skipped when empty, SYNCHRONIZE CACHE only on WCE); torn sets (one
sector); readdir cookies inside a new set; exfatd's restart rule; the reordering disk for the power-cut test; a
Windows image as a checker (asked of the partner); a combined diskd + usbd host test (not built: the two halves are
tested against each other's stub and model); MODE SENSE wedging (the start goes on); DATA PROTECT mid-mount
(`UR_REFRESH`, exfatd turns read-only on the failed write); one helper for `UR_ADD`; the memory claim measured.

## 13. Sources

- Microsoft, "exFAT file system specification" (learn.microsoft.com, 2019): 3.1.13 (VolumeFlags), 3.1.16
  (PercentInUse), 3.4 (boot checksum), 4.1 (FAT), 6.2-6.4 (entry types, checksums, the InUse bit), 7.1 (bitmap), 7.2
  (up-case table, Table 24), 7.4 (File entry), 7.6 (Stream extension, NameHash, ValidDataLength), 7.7 (names), 8.2.
- USB Mass Storage Class Bulk-Only Transport 1.0 (data-out, 6.7.3); SCSI SBC-3 (WRITE (10), SYNCHRONIZE CACHE (10),
  the WP bit 6.4.1), SPC-4 (MODE SENSE (6), sense key DATA PROTECT).
- Zenix's own D30 (fatd's crash order and dirty mark), D46, D47.
