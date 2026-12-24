# Ballpaper website

Custom Hugo site for `https://ballpaper.dev`, deployed by GitHub Pages Actions.
No npm, theme dependency, external fonts or application server. The owner's
analytics script is loaded from `https://stats.barrulus.com/script.js`.

## Build and preview

```sh
bash scripts/ci/website.sh
hugo server --source website --bind 127.0.0.1
```

Use Hugo **0.170.1**. The build script downloads the Linux x86-64 release and
checks its SHA-256 against the pin verified from the official release metadata.
It fails on warnings and runs `website/check.py`. Generated `public/` output is
ignored. The script accepts an optional output directory; it cleans that output,
so use a dedicated generated-site directory.

The checker validates internal links and fragments, assets, unique heading IDs,
one h1 per page, all search entries and the custom domain. Remote URLs and visual
layout still need separate review.

## Content

Edit guides in `docs/` and register them in `data/navigation.toml`. The content
adapter reads the original Markdown without copying it. The detailed usage page
comes from the repository README. `docs/VM_TESTING.md` and `docs/INFRASTRUCTURE.md`
are contributor references, not published guide pages.

## Screenshots

Keep one copy of each screenshot in `website/assets/screenshots/`. Use a normal
Markdown image with a repository-relative path from the README or start the path
with `../website/assets/screenshots/` from a guide. The Hugo image render hook
publishes the same image with a full-size link and lazy loading. The homepage
gallery in `layouts/partials/picker-gallery.html` generates its thumbnails from
the nine `view-*.webp` layout captures. Without JavaScript each thumbnail links
directly to the full screenshot.

The current captures are 2560×1440 WebP files. Keep the [wallpaper credits](assets/screenshots/CREDITS.md)
with the images and check artwork permissions before publishing.

## Search and assets

Search loads the static index on demand and runs locally. All guides, navigation
and the home page work without JavaScript. Hugo fingerprints the CSS and JavaScript.
Assets are self-hosted except for the configured analytics script. A meta CSP allows that
host for script loading and analytics requests. GitHub Pages does not
provide configurable response headers, so the meta CSP cannot enforce
`frame-ancestors` or replace server-level headers.

## Publish

The `CI` workflow builds on pull requests and main pushes. Only main in
`weegulus/ballpaper` uploads a Pages artifact and deploys to the `github-pages`
environment. See [the infrastructure runbook](../docs/INFRASTRUCTURE.md) for
repository, ClouDNS, HTTPS and Cachix setup. Actions-based Pages must have the
custom domain configured in GitHub settings; `static/CNAME` alone does not set it.

The `/downloads/` page uses `packaging/targets.json` as its package catalogue and
links to direct assets on the rolling `development` prerelease. The CI native
package jobs and source/checksum verification must all succeed before the release
updates. `website/check.py` checks that every target has a direct download link.
