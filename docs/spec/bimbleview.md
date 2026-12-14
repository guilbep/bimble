# The `.bimbleview` file, format version 1

A `.bimbleview` file holds a 3D scene to show: triangles, edges, and a few texts for each element.
It does not hold the model. This document tells an outside implementer how to read and write
version 1. Each part names the C file it comes from. The C code is the reference: if this text
and the code differ, the code is right and this text has a fault.

To make a file from an IFC: `bimble-ccore convert IN.ifc [OUT.bimbleview]`
(`ccore/host/main.c`, `ccore/src/ifc_view.c`), or `node ccore/tools/convert_wasm.mjs` (the same
converter as a wasm module, without the boolean kernel: openings are not cut).

## 1. Basic types

Source: `ccore/src/viewfile.c` (`put_*`, `rd_*`, `varint`), `ccore/src/meshcodec.c`.

| Name | Bytes |
|---|---|
| `u8`, `i8` | one byte |
| `u32`, `u64` | little-endian, fixed size |
| `f32`, `f64` | IEEE 754, little-endian. The writer writes `-0.0` as `0.0` |
| `varint` | unsigned LEB128: 7 bits a byte, low bits first, the high bit set on every byte but the last. At most 10 bytes |
| `zigzag(v)` | a signed 64-bit integer as a varint: `(v << 1) ^ (v >> 63)` (arithmetic shift). To decode `u`: `(u >> 1) ^ -(u & 1)` |
| `str` | a `varint` byte length, then that many bytes of UTF-8. No terminator |

Lengths are in millimetres. Model coordinates are `f64`. Mesh coordinates are `f32`, relative to
the scene origin (section HEAD).

## 2. The container

Source: `ccore/src/viewfile.c` (`write_raw`, `read_raw`, `cc_viewfile_read`), `ccore/src/inflate.c`.

A file is a stream, or one gzip member that holds the stream.

- A file that starts with the bytes `1F 8B` is gzip (RFC 1952, deflate). It must be exactly one
  member: bytes after the member are an error. The reader checks the CRC-32 and the length.
- Any other file is the stream itself ("raw").

The converter writes gzip by default and raw with `--raw`. Its gzip uses fixed Huffman codes in
one block; any inflater reads it. Compare two gzipped files after you inflate them: only the
stream is specified byte for byte.

The stream:

```
"BIMBLEVW"            8 bytes
u32 version           1
sections, to the end of the stream. Each section:
  [u8; 4] kind        four ASCII letters
  u64 length          the payload's bytes
  payload
```

There is no count of sections and no end mark. The stream ends where the last section ends.

Sections of a plain version 1 file, in this order:

| Kind | How many | Holds |
|---|---|---|
| `HEAD` | 1, first | counts and the scene origin |
| `META` | 1 | the string table, storeys, grids, densities, warnings |
| `GEOR` | 0 or 1 | the georeference |
| `ELEM` | 0 or more | shared shapes and elements, in chunks |
| `PRPZ` or `PROP` | 0 or 1, last | the elements' property sets |

Bimble's link caches use the same container with more sections (`SRCE`, `HLOD`, `TILE`, section 6).
The converter never writes them.

## 3. The sections

### HEAD

Source: `write_raw` and `read_raw` in `ccore/src/viewfile.c`.

```
varint elements           the number of elements in all ELEM sections
varint shapes             the number of shared shapes in all ELEM sections
varint stored triangles   a number for display only (see below)
f64 × 3                   the scene origin, world millimetres (x, y, z)
```

A world point is `origin + scene point`. The stored triangle count is: for each element with its
own mesh, its triangles; for each shared shape, its triangles once; plus 1 for each element that
uses a shared shape. The reader keeps this number and does not check it.

### META

Source: `write_raw` and `read_meta` in `ccore/src/viewfile.c`.

```
varint n, str × n         the string table
varint n, n × (str name, f64 elevation, str id)       storeys
varint n, n × (str tag, f64 start x, f64 start y, f64 end x, f64 end y)   grid axes
varint n, n × (str material, f64 density)             densities, kg/m3
varint n, str × n         warnings
```

- The string table holds each distinct class name, storey name, material name and family name of
  the elements, once. The writer sorts it by bytes. Elements refer to it by index.
- A storey's elevation is in millimetres. Its id is the storey's GlobalId, or empty.
- A grid axis is a line in plan, in world millimetres.
- A file made from an IFC has no densities (`cc_ifc_scene_meta` in `ccore/src/ifc_read.c`).
- Warnings are texts for the user. They say what the scene does not show as the IFC describes
  it. Example: `IfcWall: 1 opening(s) not cut (no boolean kernel in the C core)`.

The family names the writer uses (`FAMILY` in `viewfile.c`): `Concrete`, `Steel`, `Timber`,
`Masonry`, `Insulation`, `Earth`, `Glass`, `Other`. The reader takes any other family name as `Other`.

### GEOR

Source: `write_raw` and `read_raw` in `ccore/src/viewfile.c`, `cc_georef_json` in `ccore/src/georef.c`.

```
str    a JSON object, compact
```

The writer adds this section only when the scene has a georeference that is not the default.
The keys, each present only when its value is not zero (or, for `crs`, when it is known):
`rotation_deg`, `crs` (a string, for example `"EPSG:2056"`), `east_m`, `north_m`, `height_m`,
`map_rotation_deg`, `survey_point_mm` (an array of three numbers). The reader checks only that
the text is JSON.

### ELEM

Source: `write_raw`, `flush_chunk` and `read_elem` in `ccore/src/viewfile.c`.

```
varint n                          shared shapes first used in this chunk
n × (varint length, mesh)         each a BMG1 mesh (section 4), in the shape's own coordinates
varint m                          elements in this chunk
m × element
```

An element:

```
str GlobalId            the IFC file's GlobalId text, as it is in the file
str name
varint class            index in META's string table (an IFC class name, for example "IfcWall")
varint storey           index (the storey's name; may be the empty string)
varint material         index (the material's name)
varint family           index (one of the family names)
u8 kind
kind 0:  varint length, mesh      its own BMG1 mesh, in scene coordinates
kind 1:  varint shape             the index of a shared shape
         f32 × 12                 a placement: columns x, y, z, then the translation t
```

- Shapes are numbered from 0 across all chunks, in the order they appear. An element can use only
  a shape that an earlier chunk or its own chunk holds.
- A placed point is `x * p.x + y * p.y + z * p.z + t`, in scene coordinates. Here `p` is a point
  of the shape. Compute it in `f32` (`cc_placement32` in `ccore/src/scene.h`).
- The elements are in the scene's order. For a file made from an IFC this is the order of the
  products in the IFC file. Element `i` is the `i`-th element of all chunks together.
- The writer closes a chunk when its shapes and elements reach 1 MiB (`CC_VIEWFILE_CHUNK_BYTES`).
  A chunk is only a way to cut the list: a reader can show a chunk before it reads the next one.

### PRPZ: the property sets, packed

Source: `ccore/src/ifc_psets.h`, `cc_psets_pack`, `cc_psets_packed_check` and
`cc_psets_packed_entry` in `ccore/src/ifc_psets.c`; `cc_ifc_to_view` in `ccore/src/ifc_view.c`.

The converter adds this section last, unless it runs with `--no-psets`. It gives each element its
IFC property sets and quantity sets. Each distinct set is stored once: many elements share a set.
All integers are `u32`, little-endian.

```
 0  nE     elements (must equal HEAD's)
 4  nS     distinct sets
 8  nR     set references
12  nB     blocks
16  first[nE + 1]   element i's sets are refs[first[i] .. first[i + 1])
    refs[nR]        set ids, each below nS, in the element's order
    send[nS]        the end of set j in the sets' text; set j starts at send[j - 1] (0 for j = 0)
    bset[nB + 1]    block b holds the sets bset[b] .. bset[b + 1] - 1
    boff[nB + 1]    block b is blob[boff[b] .. boff[b + 1])
    blob            the blocks, one after the other
```

- `first[0]` is 0, `first` never goes down, and `first[nE]` is `nR`. `bset[0]` and `boff[0]` are 0.
- "The sets' text" is all sets joined, with no separator. A block is one gzip member. It inflates
  to exactly the text of its sets: `send[bset[b + 1] - 1] - (bset[b] ? send[bset[b] - 1] : 0)` bytes.
- The writer starts a new block when a block's text reaches 64 KiB (`CC_PSETS_BLOCK`).
- One set is a compact JSON object with sorted keys:
  `{"name":"Pset_WallCommon","properties":[{"name":"IsExternal","value":"true"}],"type":"IfcPropertySet"}`.
  `type` is `IfcPropertySet` or `IfcElementQuantity`. Every value is a string.
- Element `i`'s property sets are the JSON array `[` + its sets joined by `,` + `]`. An element
  with no set has an empty range in `first`.
- Limits of the writer (`ifc_psets.h`): 64 sets an element, 512 properties a set, 64 KiB an
  element, 256 MiB the table. What is over a limit is left out.

To read element `i` without reading the whole section: read the 16-byte head, `first[i]` and
`first[i + 1]`, the refs, `bset`, then for each set its block's `send` and `boff` entries, and
inflate that block.

### PROP: the property sets, not packed

Source: `ccore/src/ifc_psets.h`, `cc_psets_entry` in `ccore/src/ifc_psets.c`.

The converter writes PROP in place of PRPZ only when the packer refuses the table. A reader must
accept both.

```
u32 n               elements (must equal HEAD's)
u32 end[n]          the end of entry i in the text; entry i starts at end[i - 1] (0 for i = 0)
text                the entries joined
```

Entry `i` is empty, or the same JSON array as above.

## 4. The BMG1 mesh codec

Source: `ccore/src/meshcodec.c` (`cc_meshcodec_encode`, `cc_meshcodec_decode`), `ccore/src/scene.h` (`cc_mesh`).

A mesh has four arrays:

- positions: points, `f32 × 3`;
- indices: three for each triangle, each the index of a position;
- edges: the lines to draw on top of the faces (creases and outlines). Each edge is two points;
- edge normals: for an edge, the normals of its two faces, each as three signed bytes (a
  component is the byte divided by 127). All zero means "not known".

```
"BMG1"
u8 mode                 1 quantized, 0 raw
varint nv               positions
varint ni               indices (a multiple of 3)
varint ne               edges
varint nn               edge normals (at most ne; edge k has normals when k < nn)
mode 1 only: f32 × 3    lo: the lower corner of the box of all positions and edge ends
positions               nv points
indices                 ni × varint
edge ends               2 × ne codes
normals                 varint nt, nt × (i8 × 3); then 2 × nn × varint
```

**A point.** In mode 0 a point is `f32 × 3`. In mode 1 a point is three varints, one for each axis.
Each is `zigzag(k - previous k)` on that axis, where the first "previous" is 0. The coordinate is
`lo + k × 0.0625` (1/16 mm), computed in `f64`, then rounded to `f32`. The positions have one
running "previous" for each axis. The edge ends that are coded as points have their own running
"previous", which also starts at 0.

**Indices.** Each is `zigzag(index - previous index)`, the first previous is 0. Each decoded
index must be below `nv`.

**Edge ends.** Each end is one varint `c`:

- `c = 1`: a point follows, coded as above (with the edge ends' own "previous");
- `c` even: the end is a position. Its index is `previous + unzigzag(c >> 1)`. This "previous" is
  the last index used by an edge end, and starts at 0. The index must be below `nv`;
- any other odd `c` is an error.

**Normals.** `nt` distinct normals, three bytes each. Then, for each of the first `nn` edges, two
varints: the table index of the normal of face 1 and of face 2. Each must be below `nt`.

**When the writer uses mode 0.** A coordinate is not finite, or the box is wider than 2^32 steps on
an axis, or a point would come back more than 0.05 mm from its value. Otherwise mode 1.

**What the writer does.** It codes an edge end as a position when its three `f32` have the same bits
as a position (the first such position). It lists the normals in the order of first use.

Nothing may follow the mesh inside its length.

## 5. What a reader must check

Source: `read_raw`, `read_meta`, `read_elem`, `mesh`, `count` and `cc_viewfile_read` in
`ccore/src/viewfile.c`; `cc_meshcodec_decode` in `ccore/src/meshcodec.c`; `cc_gunzip` in
`ccore/src/inflate.c`. A file is untrusted input. The C reader does all of these checks and never
aborts. It answers one of four errors: not a `.bimbleview` file, a format version it does not
read, cut short, damaged (with a reason); or out of memory.

Limits:

| What | Limit | Where |
|---|---|---|
| The file | 8 GiB in a 64-bit program, 1 GiB in a 32-bit one | `CC_VIEWFILE_MAX_FILE_BYTES`, `viewfile.h` |
| The inflated stream | the larger of 64 times the file and 64 MiB | `MAX_EXPANSION`, `cc_viewfile_read` |
| One section | 1 GiB | `MAX_SECTION` |
| One PRPZ block, inflated | 1 MiB, and exactly the size its head states | `CC_PSETS_BLOCK_MAX`, `ifc_psets.h` |
| A varint | 10 bytes | `varint` |

Checks:

1. The magic is `BIMBLEVW` and at least 12 bytes are there. If not: not a `.bimbleview` file.
2. Each section's 12-byte head is there, and its length is at most what is left of the stream.
   If not: cut short.
3. `HEAD` is the first section. A second `HEAD` or a second `META` is an error. An `ELEM` before
   `META` is an error.
4. Before you allocate for a count, compare the count with the bytes left in the section. Each
   item has a smallest size (a string 1 byte, a storey 10, a grid axis 33, a density 9, an element
   7, a mesh 1). A count that cannot fit is "cut short".
5. Every `str` is valid UTF-8. Every `f64` and every placement `f32` is finite.
6. Every string index is below the table's size. Every shape index is below the number of shapes
   read so far. `kind` is 0 or 1.
7. A `HEAD`, `META`, `GEOR`, `ELEM`, `SRCE`, `PROP` or `PRPZ` section is read to its last byte.
   Bytes left inside one of them are an error.
8. At the end, the elements read equal HEAD's count, and the shapes read equal HEAD's count.
9. In a mesh: the magic, the mode (0 or 1), `nn ≤ ne`, `ni` a multiple of 3, the counts against
   the bytes left (a position needs at least 3 bytes in mode 1 and 12 in mode 0, an index 1, an
   edge 2, a normal pair 2), every index below `nv`, every edge code, every normal index below
   `nt`, no byte after the mesh.
10. In `PRPZ`: `nE` equals HEAD's elements, the arrays fit in the section, `first` starts at 0,
    never goes down and ends at `nR`. When you read an element: its range is at most 64 sets,
    each set id is below `nS`, each block's range is inside the blob, and the block inflates to
    exactly its stated size.
11. In `PROP`: `n` equals HEAD's elements, `end` never goes down, and the last end is inside the section.

The reader does not check: that mesh coordinates are finite or small (a raw mesh can hold any
`f32`; in a quantized mesh `lo` is any `f32` and the deltas are any 64-bit numbers, so a decoded
coordinate can be huge, infinite or not a number), the stored triangle count, the order of the string table, that a GlobalId is unique or well formed,
the winding of triangles. A viewer must not trust them.

## 6. Versions and unknown sections

Source: `read_raw` and `set_msg` in `ccore/src/viewfile.c`. These are facts of the C reader
(checked by `ccore/test/viewfile_test.c` and `ccore/test/ifc_view_test.c`).

- **An unknown version.** The reader refuses any version but 1. Its text: "a .bimbleview file of
  format version N; this Bimble reads version 1 (a newer Bimble made it: update Bimble)". It
  reads nothing else of the file.
- **An unknown section** after `HEAD` is skipped by its length. Its bytes are not looked at. So a
  later Bimble can add a section and keep version 1, if a reader that skips the section still
  shows a correct scene. An unknown section before `HEAD` is an error ("no header first").
- **A second `GEOR`** replaces the first. **A second `SRCE`, `PROP` or `PRPZ`** is skipped.
- **Sections of Bimble's link caches.** A link cache is a raw `.bimbleview` that Bimble writes
  beside a linked IFC (`ccore/session/link_cache.c`). It can hold:
  - `SRCE`: a `str` of JSON about the IFC file the cache was made from (its size, its time, a
    hash). The reader keeps it and checks that it is JSON;
  - `HLOD`: baked proxies (simplified geometry); `TILE`: a tile pyramid. The reader does not
    read their bytes. When they are the last sections of a raw file it remembers where they are.

  A reader of plain files must skip `SRCE`, `HLOD` and `TILE`.
- **The property sets in the C reader.** In a raw file whose last section is `PRPZ` or `PROP`, the
  reader checks the head and remembers the place of the section. Bimble then reads an element's
  sets from the file when the file is a link. In a gzipped file the reader checks the head and
  does not serve the sets: the place is in the inflated stream, not in the file. The scene opens
  the same in both cases (`ccore/test/convert_test.mjs` runs both: a link of the raw file answers
  the sets, a link of the gzipped file answers none and says "none read").

## 7. What is not in version 1

- No tiles and no levels of detail in a plain file. The whole scene is in the `ELEM` sections. A
  reader shows every element or chooses by itself what to leave out.
- No index by position, and no bounding boxes. A reader computes them from the meshes.
- No colours, no textures, no materials' looks. The family name and the IFC class are what a
  viewer has to choose a colour.
- No model: no parameters, no relations between elements, no way to edit.
- No winding rule for triangles and no vertex normals. The edge normals are for the edges only.
- No types' property sets (`IfcRelDefinesByType`), and no units for quantities.
- No random access to an element's geometry in a gzipped file: inflate the whole file first.

## 8. A reading order for a small reader

1. If the file starts with `1F 8B`, inflate it (one member, with the limit of section 5).
2. Check the magic and the version.
3. Walk the sections by their lengths. Read `HEAD`, `META`, `GEOR`. For each `ELEM`, decode the
   shapes and the elements. Skip every kind you do not know.
4. Check HEAD's counts.
5. For a picked element `i`, read its property sets from `PRPZ` (or `PROP`) when there is one.
