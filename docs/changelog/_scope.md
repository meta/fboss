# What goes in the OSS changelog

Each monthly post lists the FBOSS OSS changes that vendors need to know about.
For every change, ask: would it break a vendor's build, test or integration
automation, require them to act, or change what a result means? If yes, it
goes in.

## In scope

- Stable commits: the SDKs and integration tests a stable commit is gated on,
  and the build schedule. The gated SDKs are what a stable commit represents.
- SDKs: SDKs added to or dropped from the stable commit gate, and the default
  SAI version.
- Build: `run-getdeps.py` flags, CMake targets and options, and toolchain or
  system package changes in the build image.
- getdeps (`build/fbcode_builder`): dependencies the FBOSS build adds or drops,
  their versions, download URLs and required system packages; `getdeps.py`
  flags; and fetch or build behavior the FBOSS build relies on.
- Packaging: files added to, removed from or renamed in the `package-fboss.py`
  output, and changes to the bundled libraries.
- Testing: `run_test.py` flags, output and exit codes; test renames, removals
  and tier moves; known-bad and unsupported list formats.
- Versions: how builds and images record the versions of binaries and
  artifacts, and how to read them, such as the component version file and
  `fboss2 show version`.
- Distro: the `fboss-image` CLI, the manifest schema and build host
  requirements.
- Contributing: GitHub PR requirements, required checks and automation.
- Public interfaces: breaking changes to config schemas and `fboss2` output.

## Out of scope

- Features and fixes that change nothing vendors rely on. The GitHub history
  covers those.
- Refactors and internal-only infrastructure.
- Anything under a `facebook/` directory, and work that is not yet usable from
  the GitHub repo, even when part of it is public.
- Platform support, such as new platforms, platform names and platform-specific
  behavior.
- getdeps changes that only affect other projects' manifests, and the pinned
  revision bumps in `build/deps/github_hashes`, which stable commits cover.
- Other teams' tools, such as TAAC, OpenR and BGP, except versions FBOSS OSS
  ships or pins.
- SDK patch drops, which are tracked separately.

## Post format

- One post per month, named `YYYY-MM-DD-<month>-<year>.md` with the last day
  of the month, and `slug: YYYY-MM`.
- A one-sentence summary, then the sections. Posts show in full, without a
  truncate marker.
- Sections in this order, leaving out empty ones: Action required, Stable
  commits, Build, Packaging, Testing, Distro, Contributing, Coming up.
- Each entry says what changed, who is affected and what to do, with a link to
  the PR or file where one exists.
- One tag per section used: `action-required`, `stable-commits`, `build`,
  `packaging`, `testing`, `distro`, `contributing`, `coming-up`.
