# Website, CI and service setup

This runbook describes the first-use setup for `weegulus/ballpaper` and
`ballpaper.dev`. The Hugo site and GitHub Actions live in this repository.
External account settings are not implied by committing those files.

## What was taken from Rummage

Rummage uses custom Hugo templates, canonical Markdown docs, a SHA-256-pinned
Hugo download, an offline site checker, pinned Action commits, Nix builds and
Cachix. Pages publishes through an OIDC-enabled deployment job with its own
permissions. Ballpaper uses that same basic arrangement without Rummage's
distribution-specific packages, paid support pages or build-reuse machinery.

The initial Rummage review on 2026-12-09 found no branch protection, no enforced
Action SHA pinning, and Pages reporting `https_enforced: false` with its
certificate state `dns_changed`. Those Rummage settings were not changed.
Ballpaper should use the stronger settings below.

## GitHub repository

The repository must be public for Pages on the organisation's Free plan. The
owner approved making it public. Scan the existing history before the change.

- Set the homepage to `https://ballpaper.dev` and keep the default branch `main`.
- Set default workflow permissions to read-only; disallow Actions approving PRs.
- Require full Action commit pins. Allow GitHub-owned actions and only the two
  Cachix actions used here: `cachix/install-nix-action` and `cachix/cachix-action`.
- Enable vulnerability alerts, Dependabot security updates, secret scanning,
  push protection and private vulnerability reporting.
- After the first successful run, protect `main`: require a PR, the `Required
  checks` status against the current base, resolved conversations, and prohibit
  force pushes and deletion. Zero mandatory approvals avoids requiring the sole
  maintainer to approve their own PR. CODEOWNERS requests review of trust changes.
- Apply protection to admins. Future infrastructure fixes also go through PRs.

`CI` runs on PRs, main pushes, manual dispatch and a weekly schedule. It builds
the site, scans history with Gitleaks, lints Actions/shell, runs Nix unit/installed
checks on x86-64 and ARM64, and tests an installed x86-64 package under headless
Sway. CodeQL scans C/C++ using a traced Meson build and scans Actions separately.
Dependency updates are weekly PRs; Nix and vendored dependency changes remain
explicit maintainer work. CodeQL findings require triage in GitHub Security;
a completed analysis does not mean there are no findings.

No `pull_request_target` or privileged `workflow_run` is used. PR jobs have no
Cachix writer credential. The Cachix step reads the cache without enabling an
automatic post-build upload, then explicitly pushes the package closure only
after that platform's checks pass on main. Pages has only Pages/OIDC write rights;
CodeQL has only the security-events write right it needs. Application build
failures do not block an independently valid website deployment.

## GitHub Pages and ClouDNS

1. In the **weegulus organisation** → Settings → Pages, add `ballpaper.dev` for
   domain verification. Copy GitHub's exact TXT challenge into the ClouDNS zone
   and complete verification. Its name is normally
   `_github-pages-challenge-weegulus`; use the value GitHub actually supplies.
   Keep the TXT record after verification. Do not verify under `barrulus` instead:
   the repository is owned by `weegulus`.
2. In repository Settings → Pages, select **GitHub Actions** and set the custom
   domain to `ballpaper.dev`. Actions ignores CNAME files for this setting; the
   tracked CNAME is a checked record of intent.
3. At ClouDNS, ensure the registered domain delegates to the nameservers assigned
   to its DNS zone. Add these records (TTL 300 or the provider's default):

| Type | Host | Value |
| --- | --- | --- |
| A | apex / blank | `185.199.108.153` |
| A | apex / blank | `185.199.109.153` |
| A | apex / blank | `185.199.110.153` |
| A | apex / blank | `185.199.111.153` |
| CNAME | `www` | `weegulus.github.io.` |

   Optional IPv6: add four apex AAAA records with `2606:50c0:8000::153`,
   `2606:50c0:8001::153`, `2606:50c0:8002::153`, `2606:50c0:8003::153`.
   Replace conflicting parking records for the apex/www only; preserve mail,
   verification and unrelated service records. Do not add wildcard records.
   If restrictive CAA records exist, allow the certificate issuer required by
   GitHub Pages (Let's Encrypt).
4. Restrict the `github-pages` environment to the protected main branch.
   Push the site workflow to main and check the **Deploy website** job.
5. Wait for DNS and GitHub's certificate, then enable **Enforce HTTPS**. Verify
   `https://ballpaper.dev/`, `/docs/` and the www redirect. A `.dev` hostname needs
   working HTTPS; an HTTP-only response is not a completed launch.

The records and order follow GitHub's official
[custom-domain guide](https://docs.github.com/en/pages/configuring-a-custom-domain-for-your-github-pages-site/managing-a-custom-domain-for-your-github-pages-site)
and [verification guide](https://docs.github.com/en/pages/configuring-a-custom-domain-for-your-github-pages-site/verifying-your-custom-domain-for-github-pages).

Useful checks:

```sh
dig +short NS ballpaper.dev
dig +short A ballpaper.dev
dig +short AAAA ballpaper.dev
dig +short CNAME www.ballpaper.dev
gh api repos/weegulus/ballpaper/pages --jq '{build_type,cname,https_enforced,https_certificate}'
curl --fail --head https://ballpaper.dev/
```

## Cachix

1. Create a **public** cache, preferably named `ballpaper`, using Cachix-managed
   signing keys. Check availability; cache names are globally unique.
2. Create a write token scoped to this cache. Save it directly as the GitHub
   repository Actions secret `CACHIX_AUTH_TOKEN`. Never put it in a variable,
   source file, shell command argument or chat message. The GitHub CLI can prompt
   for a secret without echoing it:

   ```sh
   gh secret set CACHIX_AUTH_TOKEN --repo weegulus/ballpaper
   ```

3. Only after the cache and secret exist, set the non-secret repository Actions
   variable `CACHIX_CACHE` to the actual cache name. An unset variable disables
   cache integration while keeping tests/builds usable. Enabling it without a
   token intentionally fails publishing rather than silently dropping uploads.
4. Retrieve the actual cache URL and public signing key from Cachix. Add those to
   `flake.nix`'s `nixConfig.extra-substituters` and
   `extra-trusted-public-keys`; do not invent a key. Update the install guide with
   `cachix use <actual-name>`. Never disable signature checks.
5. Dispatch `CI` on main. Verify each architecture's push, then verify a clean
   consumer can substitute the exact output. A cached package does not cache a
   different source revision automatically.

See [Cachix CI setup](https://docs.cachix.org/continuous-integration-setup/).
GitHub cannot reveal an existing secret's value; replacement requires a new token.

## Local validation and limits

```sh
bash scripts/ci/website.sh
nix develop path:.#ci --command bash scripts/ci/policy.sh
nix flake check path:. --print-build-logs
nix build path:.
nix develop path:.#ci --command bash scripts/ci/integration.sh
```

Local x86-64 tests do not validate ARM64. The native ARM64 GitHub runner must pass.
Browser review of desktop/mobile layout, keyboard use, search, and disabled JS
should accompany the generated-site checks. The software Wayland suite does not
cover hardware GPUs or all compositors. No stable release/package download is
advertised until a release process actually produces one.
