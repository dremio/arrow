#!/usr/bin/env bash
#
# Licensed to the Apache Software Foundation (ASF) under one
# or more contributor license agreements.  See the NOTICE file
# distributed with this work for additional information
# regarding copyright ownership.  The ASF licenses this file
# to you under the Apache License, Version 2.0 (the
# "License"); you may not use this file except in compliance
# with the License.  You may obtain a copy of the License at
#
#   http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an
# "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
# KIND, either express or implied.  See the License for the
# specific language governing permissions and limitations
# under the License.
#

set -euo pipefail

if [ "$#" -ne 1 ]; then
  echo "Usage: $0 <source archive or directory>" >&2
  exit 2
fi

RAT_VERSION=0.13
rat_jar="apache-rat-${RAT_VERSION}.jar"
if [ ! -s "${rat_jar}" ]; then
  rat_download=$(mktemp "${rat_jar}.XXXXXX")
  trap 'rm -f "${rat_download}"' EXIT
  curl --fail --silent --show-error --location --retry 3 \
    --connect-timeout 15 --max-time 60 --retry-max-time 120 \
    --output "${rat_download}" \
    "https://repo.maven.apache.org/maven2/org/apache/rat/apache-rat/${RAT_VERSION}/${rat_jar}"
  mv "${rat_download}" "${rat_jar}"
fi

RELEASE_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

java -jar "${rat_jar}" -x "$1" > rat.txt
if "${PYTHON:-python3}" "${RELEASE_DIR}/check-rat-report.py" \
    "${RELEASE_DIR}/rat_exclude_files.txt" rat.txt > filtered_rat.txt; then
  cat filtered_rat.txt
  echo "No unapproved licenses"
else
  status=$?
  cat filtered_rat.txt
  echo "RAT audit failed. See rat.txt and filtered_rat.txt." >&2
  exit "${status}"
fi
