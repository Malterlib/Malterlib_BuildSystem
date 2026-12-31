# Bootstrap packages

When a checkout needs MTool, `mib` can download `MTool.tar.gz` from the `bootstrap/<version>`
release for the host platform and architecture. In a signed package, the file list
`MToolBootstrapPackage.bound.json` records the bootstrap version, platform and architecture.
It gives the SHA-512 digest of each regular file to install and the target of each symbolic
link to create.

The archive also contains the list itself and its five detached signature files. These six
files have no entries in the list. The signatures cover the list. Archive metadata is outside
their scope.

## Configure a signed release

Set `MalterlibBootstrapSigned` to `true` for the Malterlib binary repositories. This adds
a `Bootstrap` object to the package in `Repository.ReleasePackage`. It specifies the expected
version, platform and architecture, and the files with the trusted roots.

Put each root in a PEM file in `Malterlib/Core/Certificates` and list the files in
`Malterlib/Core/Malterlib_Core_RepositoryBinary.MHeader`:

- `MalterlibBootstrapSignatureCAs` for the classical roots of the release authority
- `MalterlibBootstrapPostQuantumCAs` for its post-quantum roots
- `MalterlibBootstrapTimestampCAs` for the timestamp services

The release authority must have a secp521r1 root and an SLH-DSA-SHAKE-256f root, and its signing
certificates must have secp521r1 and ML-DSA-87 keys. These are the defaults of CodeSigningManager.

The binary repositories' pre-commit hook rejects text files in Git LFS. Add these exceptions
to `.gitattributes` for the list and the two certificates. Keep the binary `.sig`, `.pq.sig`
and `.tst` files in LFS.

```text
MToolBootstrapPackage.bound.json !filter !diff !merge -text
MToolBootstrapPackage.bound.json.crt !filter !diff !merge -text
MToolBootstrapPackage.bound.json.pq.crt !filter !diff !merge -text
```

## Prepare and publish

1. If the repository uses `Repository.SignatureVerification`, start with
   [Adding binaries](RepositorySignatures.md#adding-binaries) and follow the steps through
   `repo-sign`. Commit any proposal changes before copying the binaries. For repositories
   without that setting, update the binaries directly.
2. Run `./mib prepare-release-package -n 'Binaries/Malterlib/*' --sign-command '["<MalterlibCloud>", "--authority", "<name>"]'`.
   The command writes the list and signs it. Omitting `--sign-command` writes the list and
   removes any previous signatures. All remotes of a repository share one list.
3. Commit the updated binaries, the list, both signatures, both certificates and the timestamp token.
4. Run `./mib release-package --pretend` to build all packages without publishing them.
   MTool verifies every package with a `Bootstrap` setting and rejects it if either signature
   is missing. It checks both signatures and the timestamp, compares the signed version,
   platform and architecture with the `Bootstrap` settings, and checks the installation files
   and links against the list. Packages without `Bootstrap` skip signature verification.
5. Run `./mib release-package` to publish. It repeats the build and verification steps for
   each release before changing that release.

## How mib checks downloads

`mib` runs before any other file is available, so it has its own copy of the roots in
`MalterlibReleaseCAs`, `MalterlibPostQuantumCAs` and `MalterlibTimestampCAs`. **An empty
`MalterlibReleaseCAs` disables download verification.** Once it is filled in, `mib` rejects
unsigned packages, so make the first signed release in this order:

1. Add the root files and list them. `mib` still accepts the published unsigned packages.
2. Publish signed packages for every supported platform and architecture. A checkout only has the
   binary repository of its host, unless `MalterlibAllBinaryRepositories` is `true` in the user
   settings.
3. Copy the signing roots into `Malterlib/Core/mib`. `mib generate` writes the script in the
   checkout root from it.

When the timestamp roots change, update them in the script too. The Tool tests check that its
roots are the same as in the files.

With verification enabled, `mib` uses `openssl` from `PATH` to check the classical signature
and timestamp. OpenSSL 3.5 or later also checks the post-quantum signature. With older OpenSSL
or LibreSSL, `mib` reports that it skipped that check. The archive still needs the signed
list and all five signature files, including `.pq.sig` and `.pq.crt`.

`mib` reads the signed list line by line. Preserve the layout that `prepare-release-package`
writes. Entries must be at the archive root. Names start with an ASCII letter, digit or
underscore and may also contain dots and hyphens after the first character.

After checking the list against the host and the archive, `mib` verifies the extracted files,
creates the links and moves the staged directory into `~/.Malterlib/bootstrap/<version>`
in one step. Only then does it run the downloaded tool.
