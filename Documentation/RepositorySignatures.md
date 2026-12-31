# Binary repository signatures

The signed manifest (`.manifest.json` by default) determines which files need signatures
and which symbolic links are allowed. You can review changes to those rules in
`.manifest.proposed.json` before signing the new manifest.

The verifier uses `ManifestPath` and `SignatureSuffix` from `Repository.SignatureVerification`
to locate the manifest and its signature. Don't change them in a repository that has a signed
manifest. The verifier would not find it, and could move the files to quarantine.

`Malterlib/Core/Build/Shared_RepositorySignatureVerification.MSettings` declares the setting.
`MalterlibVerifyBinarySignatures` defaults to `false`. Set it to `true` to enable verification
for `Binaries/Malterlib`. Once the build system has loaded, an invalid policy stops the command
so a configuration error cannot silently disable verification.

## Adding binaries

The pre-commit hook of the binary repositories rejects text files in Git LFS. Before the first
signing, add these exceptions to `.gitattributes` and publish them. Run `ListUnsignedBinaries.sh`
after that, since the verifier compares `.gitattributes` with its list until a manifest is signed.

```text
.manifest.json !filter !diff !merge -text
.manifest.proposed.json !filter !diff !merge -text
*.signature.json !filter !diff !merge -text
.certificates/*.crt !filter !diff !merge -text
```

1. **Before copying new binaries**, run `./mib update-repos` to write `.manifest.proposed.json`.
   Commit the proposal for review if it is new or changed. Running `update-repos` after copying
   the binaries can quarantine them under the old signed manifest.
2. Build with Ninja or Xcode and `MalterlibCodeSigning_SignOutputs true`. The build signs
   the files in `MalterlibCodeSigning_Files`. By default, the list includes the outputs of
   executable targets. You can add other files. Copy the binaries and their `.signature.json`
   files into the repository.
3. The Malterlib binary repositories also require a signature for `Bootstrap.version`.
   To sign it separately, run
   `MalterlibCloud --code-signing-manager-sign-files --authority '<name>' --input Bootstrap.version`
   in the binary repository. This writes `Bootstrap.version.signature.json` beside the file.
4. From the checkout root, run
   `./mib repo-sign -n '<Repository>' --sign-command '["<MalterlibCloud>", "--authority", "<name>"]'`.
   The proposal in `HEAD` must match the build system's policy. The command collects shared
   post-quantum certificates in `.certificates` and removes unused files there. It checks the
   files and links against the proposal before signing it as the manifest, then verifies
   the repository again.
5. If the package has a `Bootstrap` setting, [prepare and sign the bootstrap file list](BootstrapPackage.md#prepare-and-publish)
   before committing the binaries.
6. Commit the updated files, run `./mib repo-verify-signatures --require-clean` and push.

## Checking a worktree

`./mib repo-verify-signatures` checks repositories with a configured policy, saved verification
settings or both a default manifest and its signature. Use `--require-clean` in CI to fail
if Git reports local changes.

Git hooks use `--root <Directory>` to check one worktree. This mode skips the build system
and ignores the other command options. It requires the settings saved in
`malterlib/signature-verification-state.json` in the common Git directory, which all worktrees
share. Without `--root`, `repo-verify-signatures` saves settings only for repositories that
define `Repository.SignatureVerification`.

- The manifest must name the repository and have a valid timestamped signature. Its signature
  includes its own post-quantum certificate. See [Trusted roots](TrustedRoots.md).
- A regular file matching `Include` and no `Exclude` pattern needs a signature. Patterns match
  either the repository-relative path or the file name. The default suffix is `.signature.json`.
  `RequireTimestamp` controls timestamps on these signatures.
- Each symbolic link must match an entry in `Aliases` exactly and point to a verified file.
- The verifier checks shared ML-DSA-87 certificates in `.certificates` separately. It skips
  the proposal file and untracked files that Git ignores.

For checkouts with neither a manifest nor its signature, MTool checks file contents by SHA-256
digest and links by path and target against an embedded list. Generate the list from published
history with `Malterlib/Core/Scripts/ListUnsignedBinaries.sh` before the first signed manifest.
Set `MToolKnownUnsignedBinaries` to the list's path when building MTool.

## Quarantine and recovery

`repo-verify-signatures` moves rejected files and links to `malterlib/quarantine` in the common Git
directory. A manifest error puts **all inspected files and links** in quarantine, including
files excluded by the policy. If a move fails, the verifier may delete the original.
If MTool lacks the required roots or the list needed for an unsigned checkout, it stops
without moving files.

A failed hook can leave Git at the new commit. Restore the affected files from a trusted
commit and run `./mib repo-verify-signatures` again.

## Automatic checks

`update-repos` checks each repository with configured or saved settings after updating it,
even if the update failed. It can reuse a successful result when the Git index, saved settings
and trust data match the record in `malterlib-verified-signatures` in the worktree's Git
directory. It saves no result if Git reports missing tracked files. Unstaged edits can leave
the index unchanged. Run `./mib repo-verify-signatures` for a fresh check.

For Git commands you run yourself, the `post-checkout`, `post-merge` and `post-rewrite`
hooks check the worktree before running other hook scripts. `git reset` has no such hook.
The dispatcher skips this check when `update-repos` runs Git.

The hooks use an installed MTool because the copy in the worktree may need verification.
`update-repos` records the installed path in `malterlib/signature-verifier` in the common Git
directory. It keeps the newer build when installing into `~/.Malterlib/bootstrap/<version>`.
