# Production release hosting requirements

The manifest is served from `updates.controller.lysn.bar` and images from
GitHub Releases. Whatever hosts them must meet these requirements.

## Server

- HTTPS only, with a certificate chain in ESP-IDF's public CA bundle. A
  private or self-signed authority won't be accepted.
- A permanent manifest URL. Installed controllers can't be told a new one
  except by an update fetched from the old one, so use a domain you control,
  not a hosting provider's default name.
- Answer the manifest with `200` and no redirect: redirects are not followed.
- Manifest under 2 KB.
- Image responses must send `Content-Length` equal to the manifest's `size`.
  Don't use chunked or compressed responses. HTTPS redirects are followed
  for the image.
- A download must finish within 10 minutes, with no 15 second gap.

## Publishing

- Give each image a versioned path and never replace one in place.
- Upload the image first, then the manifest.
- Don't cache the manifest for long, or a new release will look missing.
- Build with no compiled credentials and only through
  `tools/make_release.rb`.
- Verify the published files: download both and compare the size and SHA-256.

## Signing key

- Keep it off the web host and out of any repository or CI log. A host that
  is broken into must not be able to sign firmware.
- Keep an offline backup. Without the key, controllers can only be updated
  over USB.
- Sign releases on a machine you trust. There is no rotation or revocation.

## Operating

- To withdraw a release, point the manifest at the previous one. Controllers
  that already installed it won't downgrade: publish a fixed, higher version.
- Test each release on a board before publishing it.
- Access logs hold controllers' IP addresses. Keep them only as long as
  needed.
