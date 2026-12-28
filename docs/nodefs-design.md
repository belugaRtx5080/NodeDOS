# NodeFS design (v0.3 draft)

Goal: a journaling filesystem inside the C kernel, stored on a 4 KiB block
device provided by the browser host (OPFS in a dedicated worker, IndexedDB
fallback). JavaScript moves blocks only; all filesystem logic stays in C.

## On-disk layout

- Block 0: superblock (magic `NDFS`, version, block count, inode count,
  journal start/length, CRC32C of the superblock).
- Journal area: fixed ring of records `{seq, type, block_no, crc32c, data}`.
- Inode table: `{mode, size, mtime, direct[8], indirect, crc32c}`.
- Block bitmap and inode bitmap.
- Data blocks: file contents and directory entries `{inode, name_len, name}`.

## Journaling rules

1. Every metadata change is written to the journal first, then applied.
2. A transaction commits with a commit record carrying a CRC32C over the
   whole transaction; replay applies only committed transactions.
3. `fsck` verifies bitmaps against inodes, directory entries against the
   inode table, and journal sequence continuity.

## Current state

RAMFS is the live filesystem today. `fsck`, `df` and `du` already run
against it, and the kernel journal records filesystem events, so the
NodeFS implementation can reuse the same command surface when the block
device bridge lands.
