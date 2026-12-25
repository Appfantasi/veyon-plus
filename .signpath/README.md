# Veyon Plus Windows code signing

The Windows x64 CI creates one consolidated package containing the installer,
the three Veyon Plus plugin DLLs, the Microsoft Defender report and SHA-256
manifests. The workflow labels a package SIGNED only after SignPath returns it
and Windows Authenticode verification plus a second Defender scan succeed for
the installer and all three plugin DLLs.

## SignPath project setup

1. Create or request a SignPath project for https://github.com/Appfantasi/veyon-plus.
2. Configure GitHub.com as the trusted build system and link it to the project.
3. Upload `.signpath/artifact-configurations/windows-x64.xml` as an artifact
   configuration with slug `veyon-plus-windows-x64`.
4. Create a signing policy for the intended branch and GitHub Actions submitter.
   Do not grant signing permission to untrusted pull-request builds.
5. Create a SignPath API token with submitter permission for that policy.
6. In GitHub Settings -> Secrets and variables -> Actions, add:
   - Secret `SIGNPATH_API_TOKEN`
   - Variables `SIGNPATH_ORGANIZATION_ID`, `SIGNPATH_PROJECT_SLUG`,
     `SIGNPATH_SIGNING_POLICY_SLUG`, and
     `SIGNPATH_ARTIFACT_CONFIGURATION_SLUG` (value:
     `veyon-plus-windows-x64`).

A partial configuration is an error. When no SignPath settings are configured,
the workflow creates only an explicitly labelled UNSIGNED package. If signing
or post-signing verification fails, the job fails and does not upload a final
package.

## Open-source certificate eligibility

A free certificate from SignPath Foundation is subject to its current
open-source eligibility and review requirements. Eligibility must be confirmed
with SignPath. This repository is Veyon-derived, and the Foundation has
additional conditions for forks and included components. Do not describe the
software as signed until the signed workflow artifact passes post-signing
verification.

## Package verification

The ZIP contains `SHA256SUMS.txt`, listing SHA-256 digests of every file
inside the package except the manifest itself. The workflow also provides a
sidecar SHA-256 file for the final ZIP. The Defender report is included in the
package and retained as a separate workflow artifact for audit.
