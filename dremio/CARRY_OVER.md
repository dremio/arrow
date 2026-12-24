<!---
  Licensed to the Apache Software Foundation (ASF) under one
  or more contributor license agreements.  See the NOTICE file
  distributed with this work for additional information
  regarding copyright ownership.  The ASF licenses this file
  to you under the Apache License, Version 2.0 (the
  "License"); you may not use this file except in compliance
  with the License.  You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

  Unless required by applicable law or agreed to in writing,
  software distributed under the License is distributed on an
  "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
  KIND, either express or implied.  See the License for the
  specific language governing permissions and limitations
  under the License.
-->

# Dremio carry-over commits for the Flight SQL ODBC release branches

This branch (`dremio-odbc-carry-over`) is the upstream `apache-arrow-<version>`
tag plus every commit Dremio needs on top of it. A release is a tag on this
branch, and the release PR (base `fsql-<major>-parent-branch`, which points at the
upstream tag) shows all of these commits.

## Commits

Commits are tracked by title and purpose, not hash: cherry-picks get a new hash
on every branch.

| Commit | Kind | Why it exists | Upstream PR |
|---|---|---|---|
| Remove saved cache steps to allow CI | Dremio-only | Removes the `apache/infrastructure-actions/stash` cache steps so CI runs on `dremio/arrow` | n/a |
| Fix macOS PKG ownership to be sudo | Pending upstream | Keeps root ownership of files in the universal macOS PKG (`sudo` on the pkgutil steps, `chown` of the result) | [apache/arrow#55321](https://github.com/apache/arrow/pull/55321) (open; moves this logic into `ci/scripts/odbc_macos_universal_pkg.sh`) |
| Extend macOS ODBC build timeout | Dremio-only | Raises the macOS ODBC job timeout from 120 to 180 minutes (Intel builds OpenSSL and bundled dependencies from source) | n/a, not planned |
| Temporarily run only the ODBC jobs in cpp_extra.yml | Dremio-only | `if: false` on the docker, msvc-arm64 and JNI jobs so only the ODBC jobs run on `dremio/arrow` | n/a |
| Add ODBC CPack RPM workflow (important) | Dremio-only | Linux ODBC RPM via CPack: workflow, AlmaLinux 9 Dockerfile, `compose.yaml`, CMake, postinst/postrm | n/a |
| Indicate ODBC is built from Dremio | Dremio-only | CPack vendor, contact and package description, and the macOS welcome text | n/a |
| Use OpenSSL 3.6.5 for macOS build | Per-release | Installs `openssl@3.6`, fails if it is older than 3.6.5, and passes `OPENSSL_ROOT_DIR` for both ARM64 and Intel. Re-check the version every release (checklist item 1) and amend this commit | n/a |
| GH-55790: Implement SQLCancel (#55950) | In `upstream/main`, no release tag yet | SQLCancel was an unimplemented placeholder, so Excel and Power BI could not cancel a long fetch and resubmitted the query. Implements cancellation while fetching rows (Jira DX-106874, Excel duplicate queries). Cherry-picked with `-x` | [apache/arrow#55950](https://github.com/apache/arrow/pull/55950), merged 2026-12-23. Drops out when rebased onto the tag that contains it (expected FSQL 28) |
| GH-55906: Bump zlib to 1.4 (#55907) | In `upstream/main`, no release tag yet | Resolves CVE-2026-85091 and CVE-2026-4738 (Jira DX-128916). Cherry-picked with `-x` | [apache/arrow#55907](https://github.com/apache/arrow/pull/55907), merged 2026-12-23. Drops out when rebased onto the tag that contains it (expected FSQL 28) |

"Pending upstream" commits should be dropped from this stack once the upstream
PR is in the release tag being rebased onto. Dremio-only commits stay for every release.
Commits marked "In `upstream/main`, no release tag yet" are upstream cherry-picks made so
the release does not wait for the next upstream tag. They need no tracking: they
become empty and drop out on the next rebase (confirm with `git cherry`).

## Per-release commit

The OpenSSL commit changes every release: use the latest patch of the minor
version, check it for CVEs, and amend the commit (version in the install step, the
version check and the comments).

## Jira tickets that must be cherry-picked

Every JIRA whose fix version is `FSQL <release version>` must be in the release,
unless its change is already on the branch or already merged into `upstream/main`
(and so in the upstream tag being rebased onto).

The Jira fix version is the source of truth, not this file, so a ticket that is
forgotten here is still caught by the release-time check below.

If a ticket is mentioned in this file but its fix version is not set to the
release, do not guess: ask the person working on it (or the release owner) to
check whether it belongs in the release. The fix version is normally the single
source of truth, so a mismatch means either the fix version or this file is wrong,
and the owner decides which.

- Release report for FSQL 27.0.0 (version id 21641):
  https://dremio.atlassian.net/projects/DX/versions/21641/tab/release-report-all-issues
- JQL: `project = DX AND fixVersion = "FSQL <release version>"`

### Release-time check

For each ticket, take the `GH-<n>` number from its title and check where the
change is:

```bash
tag=apache-arrow-<new-version>
for n in <GH numbers from the Jira titles>; do
  echo "GH-$n  tag: $(git log $tag --format=%h --grep="GH-$n" | head -1)" \
       " branch: $(git log dremio-odbc-carry-over --format=%h --grep="GH-$n" | head -1)" \
       " upstream/main: $(git log upstream/main --format=%h --grep="GH-$n" | head -1)"
done
```

- In the tag or on the branch: nothing to do.
- Only in `upstream/main`: it arrives with the next tag; cherry-pick it only if it is
  urgent.
- In none of them: cherry-pick it and add a row to the commit table above.
- No code change (docs, triage, follow-ups): nothing to cherry-pick.
- No GH number in the title: find the PR or commit from the Jira, then check it.

### FSQL 27.0.0 (checked 2026-12-23)

Already in the 27.0.0 tag and on this branch, no action: DX-126999 (GH-51614),
DX-127583 and DX-127596 (GH-53818), DX-127725 (GH-54638), DX-128069 (GH-55275),
DX-128347 (GH-55432), DX-128573 (GH-55603), DX-128760 (GH-55710), DX-128764 (GH-55748).

Cherry-picked from `upstream/main` (not in the 27.0.0 tag): DX-128916 (GH-55906, zlib 1.4,
#55907) and DX-106874 (GH-55790, SQLCancel, #55950).

Not in the tag, on this branch or in `upstream/main`:

| Jira | GH | Upstream | Action |
|---|---|---|---|
| DX-105794 macOS `SQL_C_CHAR` encoding | GH-56065 | [apache/arrow#56269](https://github.com/apache/arrow/pull/56269), open (`useMacOSEncoding` option) | Decide |
| DX-127155 upload macOS PKG in CI | GH-51694 | [apache/arrow#55321](https://github.com/apache/arrow/pull/55321), open | Same PR as the PKG ownership row above |
| DX-128475 installer improvements | GH-56348 (the Jira title says GH-56438) | [apache/arrow#56349](https://github.com/apache/arrow/pull/56349), open | Cherry-pick once decided; use Dremio's package id (see notes below) |

No GH number in the title, so the PR or commit still has to be identified:
- In Review: DX-59700 (project Id), DX-101496 (tokens with `++`), DX-128833 (Linux
  `wstring_convert` on invalid UTF-8).
- To Do or Needs Triage: DX-128476 (macOS install path), DX-129037 (Windows driver
  path), DX-127576, DX-127577, DX-127595, DX-128343, DX-128615.

No cherry-pick needed (meta, docs or follow-up): DX-128058, DX-128212, DX-128922,
DX-129367. DX-128477 ("built from Dremio") is covered by the commit above.

### Notes for specific cherry-picks

- **apache/arrow#56349 (GH-56348, DX-128475): use Dremio's package id.** The PR
  changes the installer title and the macOS package ids to `org.apache.arrow.*`
  (`CPACK_PRODUCTBUILD_IDENTIFIER` becomes `org.apache.arrow.flight.sql.odbc`, and
  the pkg ids become `org.apache.arrow.flight.sql.odbc.ArrowFlightSQLODBC` and
  `...Docs`). When cherry-picking, keep Dremio's id from the carry-over commit
  "Set package id to `com.dremio.arrow.flight.sql.odbc`" (it sets
  `CPACK_PRODUCTBUILD_IDENTIFIER` in `cpp/src/arrow/flight/sql/odbc/CMakeLists.txt`)
  instead of the `org.apache.arrow` value, and use the `com.dremio` prefix for the
  other package ids the PR adds. Expect a conflict in that file.

Update this list when a ticket is cherry-picked, lands upstream or is identified.

## Cutting a release

```bash
git fetch upstream tag apache-arrow-<new-version>

# 0. Run the Jira fix-version check above and cherry-pick what is missing.

# 1. Finish with the previous release PR (merge or close it) and tag the previous
#    release first, so nothing is lost when the branch is rebased.
git tag fsql-<old-version> dremio-odbc-carry-over
git push origin fsql-<old-version>

# 2. Rebase onto the new tag. Commits that landed upstream become empty and are
#    dropped; confirm by upstream PR number, since squashed commits may not be
#    detected by patch id.
git checkout dremio-odbc-carry-over
git rebase --onto apache-arrow-<new-version> apache-arrow-<old-version>
git cherry -v apache-arrow-<new-version> dremio-odbc-carry-over

# 3. Re-check and amend the OpenSSL commit, then push the branch.
# 4. Push fsql-<major>-parent-branch at the new tag, open the release PR from
#    dremio-odbc-carry-over into it, and tag the commit that is released.
```

Never rebase the branch while a release PR from it is still open: the open PR
follows the branch.

Update the table above and the Jira tracking ticket whenever a commit is added,
dropped or merged upstream.
