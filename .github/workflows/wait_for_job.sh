#!/bin/bash
# Wait for a job of this workflow run that may get no runner, and exit with its verdict (gh reads
# GH_TOKEN and GH_REPO from the environment; the token needs actions: read). Used by
# macos_dmg_publish.yml for Natron-Tests on macOS 15, which doesn't block anything
# when GitHub has no runner for it, but blocks like the latest-runner tests when it runs ("CI and
# packages" in Documentation/source/maintainers/guidelines.rst).
#
#   wait_for_job.sh NAME QUEUE_MINUTES
#
# NAME is the end of the job's name (a job of a called workflow is named "CALLER / NAME", and
# "CALLER / CALLED / NAME" one level deeper); exactly one job of the latest attempt of this run
# must have it. Whether the job got a runner is read from its runner_name. Exit status:
#   0  the job succeeded, or got no runner: it completed without a runner (cancelled, or failed
#      before one was assigned), or it still has none QUEUE_MINUTES after this script started (it
#      is then left queued: its result, if it ever runs, changes nothing that depends on this
#      script);
#   1  the job ran on a runner and didn't succeed, or no such job (10 minutes after this script
#      started), or more than one;
#   2  usage.
# A failed API call is retried at the next poll: the caller's timeout-minutes bounds the wait, and
# must leave the job time to run after QUEUE_MINUTES.
set -euo pipefail

usage() { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
[[ $# == 2 && $2 =~ ^[0-9]+$ ]] || usage
export JOB_NAME=$1
queue_minutes=$2
poll_seconds=300

while :; do
    # "<status> <conclusion> <runner name>" of the matching jobs (gojq's env, not --arg); the
    # runner name, which may contain spaces, is empty until a runner is assigned
    if ! jobs=$(gh api --paginate "repos/$GH_REPO/actions/runs/$GITHUB_RUN_ID/jobs?filter=latest" \
        --jq '.jobs[] | select(.name | endswith(" / " + env.JOB_NAME)) | "\(.status) \(.conclusion) \(.runner_name // "")"'); then
        echo "::warning::gh api failed, retrying in $poll_seconds seconds"
        sleep "$poll_seconds"
        continue
    fi
    n=$(grep -c . <<< "$jobs" || true)
    if ((n > 1)); then
        echo "::error::$n jobs named ... / $JOB_NAME"
        exit 1
    elif ((n == 0)); then
        if ((SECONDS >= 600)); then
            echo "::error::no job named ... / $JOB_NAME"
            exit 1
        fi
    else
        read -r status conclusion runner <<< "$jobs"
        echo "$(date -u '+%F %T') $JOB_NAME: $status $conclusion ${runner:-(no runner)}"
        no_runner=''
        if [[ $status == completed ]]; then
            if [[ $conclusion == success ]]; then
                exit 0
            elif [[ -n $runner ]]; then
                echo "::error::$JOB_NAME: $conclusion (runner $runner)"
                exit 1
            fi
            no_runner="$conclusion without a runner"
        elif [[ -z $runner ]] && ((SECONDS >= queue_minutes * 60)); then
            no_runner="still $status without a runner after $queue_minutes minutes (its result is ignored)"
        fi
        if [[ -n $no_runner ]]; then
            echo "::warning::$JOB_NAME $no_runner: not blocking"
            echo "$JOB_NAME $no_runner: not blocking" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
            exit 0
        fi
    fi
    sleep "$poll_seconds"
done
