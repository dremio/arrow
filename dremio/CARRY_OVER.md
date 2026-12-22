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

This branch (`dremio-odbc-carry-over`) holds the commits that every Dremio
`<version>-patched` release branch needs on top of the upstream
`apache-arrow-<version>` tag. Each release branch is the upstream tag plus this
stack, plus a few per-release commits (see below).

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

"Pending upstream" commits should be dropped from this stack once the upstream
PR is in the release tag being rebased onto. Dremio-only commits stay for every release.

## Not in this stack (re-checked every release)

- The OpenSSL version used by the macOS build (release checklist item 1): use the
  latest patch of the minor version and check it for CVEs.

## Cutting a release branch

```bash
git fetch upstream tag apache-arrow-<new-version>

# 1. Rebase the stack onto the new tag. Commits that landed upstream become empty
#    and are dropped; confirm by upstream PR number, since squashed commits may
#    not be detected by patch id.
git checkout dremio-odbc-carry-over
git rebase --onto apache-arrow-<new-version> apache-arrow-<old-version>
git cherry -v apache-arrow-<new-version> dremio-odbc-carry-over

# 2. Cut the release branch from the tag and apply the stack.
git checkout -b <new-version>-patched apache-arrow-<new-version>
git cherry-pick apache-arrow-<new-version>..dremio-odbc-carry-over

# 3. Add the per-release commits (OpenSSL) on top, then push the branch to origin.
```

Update the table above and the Jira tracking ticket whenever a commit is added,
dropped or merged upstream.
