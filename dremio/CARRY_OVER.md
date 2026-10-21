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

"Pending upstream" commits should be dropped from this stack once the upstream
PR is in the release tag being rebased onto. Dremio-only commits stay for every release.

## Per-release commit

The OpenSSL commit changes every release: use the latest patch of the minor
version, check it for CVEs, and amend the commit (version in the install step, the
version check and the comments).

## Cutting a release

```bash
git fetch upstream tag apache-arrow-<new-version>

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
