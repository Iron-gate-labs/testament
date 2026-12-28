# Security policy

Testament is a local-first desktop application. Core reading and study work offline. Mail, Fellowship, Browser and Downloads run only when the user configures them.

## Supported versions

The current development line is 1.0.0-beta. Earlier versions are not supported.

## Reporting

Send suspected vulnerabilities privately to Iron Gate Labs through the project contact on https://irongatelabs.net. Include the Testament version, the platform, and a description of the issue. Do not include passwords, private keys, prayer journals or other personal study data.

## Design notes

- TLS certificate verification stays enabled. Testament does not offer an "ignore certificate errors" default.
- Mail and Fellowship passwords belong in the desktop keyring when the user allows it. They are not written into plaintext configuration as the preferred store.
- HTML email and Library HTML imports are rendered without script execution. Remote tracking images in mail stay blocked by default.
- The Browser uses Qt WebEngine. Local Testament content is not a privileged API surface for arbitrary remote pages.
- Personal backups exclude passwords, tokens and key files.
- Optional local AI stays disabled until configured. Prayer journals and private notes are not sent automatically.

## Out of scope for this beta

Live qualification against public IRC, XMPP, NNTP and commercial mail providers is incomplete. Treat those workspaces as beta software.
