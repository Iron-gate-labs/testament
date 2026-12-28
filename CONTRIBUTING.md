# Contributing to Testament

Testament is developed by Iron Gate Labs. This file describes how to work on the source tree.

## Before you change code

1. Read `LICENSE.md` and `packaging/notices/`.
2. Keep the application local-first. Do not add mandatory accounts, telemetry, advertising or cloud services.
3. Do not add copyrighted Bible translations, restricted lexicons, or artwork of uncertain provenance.
4. Keep network features opt-in. Do not auto-connect, auto-register or auto-post.

## Build and test

```sh
python3 tools/content/build-content.py
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd build && QT_QPA_PLATFORM=offscreen ctest --output-on-failure
```

Use an isolated profile when launching the application. Do not point tests at a personal study database.

## Content

Only resources marked approved or verified-default in `packaging/resource-approvals.json` may enter a redistributable package. Held resources stay out of release staging.

## Security

Report suspected vulnerabilities privately to Iron Gate Labs. Do not open a public issue that includes credentials, private notes or exploit details against a live service.
