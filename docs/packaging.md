# Packaging ween32

A program that uses ween32 names it in its `build.zig.zon`, and there are two
ways to do that. **Both are right; they are right for different programs**, and
the difference is whether the program is being developed *against* a ween32
that changes hourly.

```zig
// a checkout beside this one
.ween32 = .{ .path = "../ween32" },

// a package anybody can fetch
.ween32 = .{
    .url = "https://github.com/jdmichaud/ween32/releases/download/v0.1.0/ween32-0.1.0.tar.gz",
    .hash = "ween32-0.1.0-...",
},
```

**The path form is for a program being built with the library.** wordpad is on
it: its frame and this library's controls move together, hour by hour, and a
`.url` would mean cutting a release before an application could use a fix that
was written for it. It also costs something, and the cost is worth naming: a
tree that has no ween32 at that relative path cannot build, so anything that
checks such a program out somewhere else (a throwaway checkout for
verification, say) has to put a ween32 beside it too.

**The URL form is for a program that is finished with the library.** notepad is
on it: it wants to be buildable anywhere, by anybody, with nothing beside it.

## Making the package

```sh
tools/package.sh --verify
```

writes `build/package/ween32-<version>.tar.gz`, prints the hash a consumer's
`build.zig.zon` needs, and then **builds a throwaway consumer from it** -- once
against the host through the library, once against real win32 out of the
packaged headers.

That last part is the point of the script rather than a flourish. **The one
mistake this arrangement makes is a file left out of `.paths`, and nothing in
this repository can see it**: `zig build`, `make`, and `tools/verify.sh` all
have the whole tree in front of them whether or not the manifest lists it. Only
something built from the tarball can tell. Taking `fonts` out of `.paths` was
tried while writing this: the package builds, fetches and hashes without a
murmur, and the consumer answers `compile lib ween32 1 errors`.

The consumer is written by the script rather than being one of ours, so that
when it fails there is exactly one thing it can be failing about; and it
`#include`s `<ween32.h>` as well as linking the library, because a package that
carries the sources and not the headers is the same failure as an
`installHeadersDirectory` copy that comes out empty -- the one
`ween32.addHeaders` exists to route around.

## Two things about `zig fetch` that are worth knowing before you design around them

**The hash is of the unpacked tree, not of the tarball's bytes.** Measured with
two tarballs of the same files: 1,315,509 bytes against 1,333,473, different
mtimes, different member order, different md5 -- and the same hash. So this
does not need a reproducible archive, and a timestamp inside one is harmless.
What must not move is the **file set**: the whole repository hashes differently
from the `.paths` set, so what is served has to be what was hashed.

**A `.path` dependency cannot be a tarball.** Zig wants a directory there and
says `NotDir`. A package is consumed by URL or not at all -- which is why
`package.sh` verifies through a `file://` URL rather than a path, and why it
needs no server to do it.

## Releasing

```sh
tools/release.sh [patch|minor|major]
```

runs `verify.sh` and `package.sh --verify` **before** it tags -- a tag pointing
at a commit that fails its own checks cannot be withdrawn once anybody has
fetched it -- then tags `v<version>`, bumps `.version` in `build.zig.zon` and
commits that. Nothing is pushed; it prints the two push commands.

CI does the rest: the `package` job runs `tools/package.sh --verify` on every
push, and on a `v*` tag the same job attaches the tarball to the release. **The
hash in the job's output is the one a consumer pins.**

## Moving a program from one form to the other

To go from a checkout to a package:

```sh
cd ween32 && tools/package.sh          # prints the hash
```

and put the release URL and that hash in the program's `build.zig.zon`. To go
back, replace both fields with `.path = "../ween32"`. Nothing else in a build
script changes: `b.dependency("ween32", ...)`, `w.artifact("ween32")`,
`ween32.addHeaders` and `ween32.addResources` read the same either way.
