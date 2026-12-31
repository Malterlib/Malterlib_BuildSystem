# Trusted roots

Run `./mib list-trusted-roots` to see which certificates MTool trusts for binary repositories.
The command shows each root's purpose, subject, source and SHA-256 fingerprint.

## Trust a signing authority locally

Save each root as a separate PEM file with a `.crt` extension. Put the classical root in
`~/.Malterlib/TrustedRoots/Signature/` and the post-quantum root in
`~/.Malterlib/TrustedRoots/PostQuantum/`. These roots apply to all binary repositories
that MTool verifies. Only MTool supplies timestamp roots.

`CTrustedRoots::fs_ForRepositories` combines these local roots with the embedded roots.
Tests can set the `MalterlibUserDirectory` environment variable to give
`fg_GetMalterlibUserDirectory` a separate directory in place of `~/.Malterlib`.

## Embed roots in MTool

`MToolTrustedSignatureCAs`, `MToolTrustedPostQuantumCAs` and `MToolTrustedTimestampCAs`
in `Malterlib/Tool/Apps/MTool/Malterlib_Tool_App_MTool.MHeader` list the roots to embed. By
default, they are the roots for [bootstrap packages](BootstrapPackage.md#configure-a-signed-release).
When you replace one of those, keep the earlier root in the MTool list while you still trust
it so older checkouts continue to verify. Use one PEM certificate per file and unique file
names within each list.

Bootstrap packages are verified only with the roots for bootstrap packages, not with earlier
roots or those in `~/.Malterlib`.
