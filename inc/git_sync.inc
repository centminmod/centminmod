#!/bin/bash
######################################################
# inc/git_sync.inc
# Rebase-aware sync helper for Centmin Mod's git
# checkout at /usr/local/src/centminmod.
#
# Exported:
#   _cmm_git_sync_impl <branchname> [<workdir>]
#   _cmm_git_reclone <branchname> <git url> [<workdir>]
#     (fresh clone swapped in, see the comment above the function)
#
# Return codes:
#   0 = updated (or already current) — caller may run post-update steps
#   1 = nothing to do / skipped — caller should treat as no-op
#   2 = error — caller should surface to user
#
# Behavior:
#   - Fast-forward case: stash (with refs/stash sentinel), pull --ff-only,
#     pop only the stash entry we created.
#   - Local-ahead case: warn, skip (return 1) — never rewinds local commits.
#   - Diverged case (upstream rebase / force-push): tag HEAD as
#     cmupdate-pre-resync-<epoch>, save dirty WT to stash (sentinel-checked),
#     hard reset to origin/<branch>. Refuses to reset if stash failed AND
#     working tree is dirty.
#
# EL6 git 1.7.1 and EL7 git 1.8.3.1 compatible:
#   - Fetches with an explicit refspec: before git 1.8.4, `git fetch origin
#     <branch>` only wrote FETCH_HEAD and left origin/<branch> stale. No
#     --prune: git 1.7.1 then deletes every other origin/* tracking ref.
#   - Ancestry checks compare git merge-base output instead of using
#     git merge-base --is-ancestor (git 1.8.0+).
#   - Uses git stash save -u (legacy syntax), not git stash push. -u needs
#     git 1.7.7+; when the stash fails, a dirty tree is never hard-reset.
######################################################

# True when commit $1 is an ancestor of commit $2.
_cmm_git_is_ancestor() {
  local base
  base=$(git merge-base "$1" "$2" 2>/dev/null) || return 1
  [ "$base" = "$(git rev-parse "$1")" ]
}

_cmm_git_sync_impl() {
  local branch="$1"
  local workdir="${2:-/usr/local/src/centminmod}"
  local forum_url='https://community.centminmod.com/forums/install-upgrades-or-pre-install-questions.8/'

  if [ -z "$branch" ]; then
    echo "git_sync: ERROR — no branch name supplied"
    return 2
  fi
  if [ ! -d "$workdir/.git" ]; then
    echo "git_sync: ERROR — $workdir/.git not found (not a git checkout)"
    return 2
  fi

  pushd "$workdir" >/dev/null 2>&1 || { echo "git_sync: ERROR — could not enter $workdir"; return 2; }

  # A stash pop that conflicted on an earlier run leaves unmerged files, which
  # block git stash and git merge on every later run: say how to clear them.
  if [ -n "$(git ls-files -u 2>/dev/null)" ]; then
    echo "git_sync: ERROR — unresolved git conflicts in $workdir:"
    git ls-files -u 2>/dev/null | cut -f2 | sort -u | sed "s/^/    /"
    echo "  Keep the committed version of each file listed with:"
    echo "    cd $workdir && git checkout HEAD -- <file>"
    echo "  Your earlier local changes stay in: cd $workdir && git stash list"
    echo "  Then run cmupdate again. Help: $forum_url"
    popd >/dev/null 2>&1
    return 2
  fi

  echo "Checking for updates on origin/$branch ..."
  if ! git fetch origin "+refs/heads/${branch}:refs/remotes/origin/${branch}" 2>&1; then
    echo "git_sync: ERROR — git fetch failed for origin/$branch (network or auth)"
    popd >/dev/null 2>&1
    return 2
  fi

  if ! git rev-parse --verify --quiet "origin/$branch" >/dev/null; then
    echo "git_sync: ERROR — branch '$branch' not found on remote (renamed or deleted?)"
    popd >/dev/null 2>&1
    return 2
  fi

  # Track origin/$branch from the checked out branch. The update checks for
  # centmin.sh menu 24 exit, gitenv_update and dmotd compare HEAD with @{u},
  # so an old checkout on a local master branch tracking origin/master kept
  # reporting updates after every sync.
  local head_branch
  head_branch=$(git symbolic-ref -q HEAD 2>/dev/null)
  head_branch=${head_branch#refs/heads/}
  if [ -n "$head_branch" ] && { [ "$(git config "branch.${head_branch}.remote")" != 'origin' ] || [ "$(git config "branch.${head_branch}.merge")" != "refs/heads/$branch" ]; }; then
    git config "branch.${head_branch}.remote" origin
    git config "branch.${head_branch}.merge" "refs/heads/$branch"
  fi

  local local_sha remote_sha
  local_sha=$(git rev-parse HEAD)
  remote_sha=$(git rev-parse "origin/$branch")

  if [ "$local_sha" = "$remote_sha" ]; then
    local short_sha
    short_sha=$(git rev-parse --short HEAD 2>/dev/null)
    echo "Already up to date with origin/$branch at ${short_sha}."
    popd >/dev/null 2>&1
    return 1
  fi

  if _cmm_git_is_ancestor HEAD "origin/$branch"; then
    # ---- FAST-FORWARD CASE ----
    local stash_before stash_after stash_rc
    echo "Fast-forwarding $branch to origin/$branch ..."
    stash_before=$(git rev-parse --verify refs/stash 2>/dev/null || echo none)
    git stash save -u "cmupdate-autostash-$(date +%s)" >/dev/null 2>&1
    stash_rc=$?

    if ! git merge --ff-only "origin/$branch"; then
      echo "git_sync: ERROR — git merge --ff-only failed unexpectedly after merge-base check"
      popd >/dev/null 2>&1
      return 2
    fi

    echo "Updated to $(git log -1 --pretty='%h %s')."

    if [ "$stash_rc" = "0" ]; then
      stash_after=$(git rev-parse --verify refs/stash 2>/dev/null || echo none)
      if [ "$stash_after" != "$stash_before" ]; then
        if ! git stash pop --quiet 2>/dev/null; then
          echo "git_sync: WARNING — local changes could not be re-applied cleanly"
          echo "  Your original changes are preserved in 'cd $workdir && git stash list'"
          if [ -n "$(git ls-files -u 2>/dev/null)" ]; then
            echo "  These files now hold <<<<<<< conflict markers:"
            git ls-files -u 2>/dev/null | cut -f2 | sort -u | sed "s/^/    /"
            echo "  Keep the committed version with: cd $workdir && git checkout HEAD -- <file>"
            echo "  or resolve the markers by hand, then run cmupdate again."
          else
            echo "  Resolve any <<<<<< conflict markers manually, then 'git stash drop' when done."
          fi
          popd >/dev/null 2>&1
          return 2
        fi
      fi
    fi
    popd >/dev/null 2>&1
    return 0
  fi

  if _cmm_git_is_ancestor "origin/$branch" HEAD; then
    # ---- LOCAL-AHEAD CASE ----
    echo "git_sync: local HEAD is ahead of origin/$branch — refusing to rewind. Skipping update."
    popd >/dev/null 2>&1
    return 1
  fi

  # ---- DIVERGED CASE (upstream rebase / force-push) ----
  local ts recovery_tag dirty stash_before stash_after stash_rc stash_created
  ts=$(date +%s)
  recovery_tag="cmupdate-pre-resync-$ts"

  dirty=$(git status --porcelain 2>/dev/null)

  if ! git tag -f "$recovery_tag" HEAD >/dev/null 2>&1; then
    echo "git_sync: ERROR — could not create recovery tag $recovery_tag (refusing to reset without one)"
    popd >/dev/null 2>&1
    return 2
  fi

  stash_before=$(git rev-parse --verify refs/stash 2>/dev/null || echo none)
  git stash save -u "cmupdate-pre-resync-$ts" >/dev/null 2>&1
  stash_rc=$?
  stash_after=$(git rev-parse --verify refs/stash 2>/dev/null || echo none)

  if [ "$stash_rc" != "0" ] && [ -n "$dirty" ]; then
    echo "git_sync: ERROR — could not save local changes to a stash"
    echo "  Working tree is dirty. Refusing to hard-reset and lose your changes."
    echo "  Resolve with:  cd $workdir && git status   (review/commit/discard changes)"
    echo "  Then re-run cmupdate. Recovery tag: $recovery_tag"
    echo "  Help: $forum_url"
    popd >/dev/null 2>&1
    return 2
  fi

  if [ "$stash_after" != "$stash_before" ]; then
    stash_created=1
  else
    stash_created=0
  fi

  if ! git reset --hard "origin/$branch"; then
    echo "git_sync: ERROR — git reset --hard origin/$branch failed"
    echo "  Recovery tag $recovery_tag still points at your previous code."
    if [ "$stash_created" = "1" ]; then
      echo "  Local changes preserved in: cd $workdir && git stash list"
    fi
    popd >/dev/null 2>&1
    return 2
  fi

  chmod +x centmin.sh 2>/dev/null

  echo
  echo "  GitHub rewrote the $branch history (rebase / force-push)."
  echo "  Centmin Mod local code has been resynced to origin/$branch."
  echo "  Recovery tag: $recovery_tag"
  if [ "$stash_created" = "1" ]; then
    echo "  Local changes saved to: cd $workdir && git stash list"
  fi
  echo "  Roll back with: cd $workdir && git reset --hard $recovery_tag"
  echo

  popd >/dev/null 2>&1
  return 0
}

# Replace <workdir> (default /usr/local/src/centminmod) with a fresh
# git clone of <branchname> from <git url>, used by centmin.sh menu 23.
#   - Clones into a new mktemp directory next to <workdir>, with one retry,
#     and checks that it is on <branchname> and that centmin.sh is not empty
#     and passes bash -n before the current tree is touched.
#   - Then renames the current tree to <workdir>-prev-<YYYYMMDD-HHMMSS>
#     and moves the new tree in. Only that one previous tree is kept:
#     older <workdir>-prev-<YYYYMMDD-HHMMSS> directories are removed after
#     the new tree is in place.
#   - Changes to the parent directory and works with absolute paths,
#     because the caller usually runs from inside <workdir>, which gets
#     renamed. The current directory is left at the parent directory, as
#     the earlier menu 23 code did with cd /usr/local/src.
# Return codes:
#   0 = new tree in place at <workdir>
#   1 = failed, the messages say where the current code base is
_cmm_git_reclone() {
  local branch="$1"
  local url="$2"
  local workdir="${3:-/usr/local/src/centminmod}"
  local parent name newdir prev d clone_rc

  workdir="${workdir%/}"
  parent="${workdir%/*}"
  name="${workdir##*/}"
  if [ -z "$branch" ] || [ -z "$url" ]; then
    echo "git_reclone: ERROR — no branch name or git url supplied"
    return 1
  fi
  case "$workdir" in
    /?*/?*) ;;
    *)
      echo "git_reclone: ERROR — $workdir is not an absolute directory path"
      return 1
      ;;
  esac

  cd "$parent" 2>/dev/null || { echo "git_reclone: ERROR — could not enter $parent"; return 1; }
  newdir=$(mktemp -d "${parent}/.${name}-new.XXXXXX") || {
    echo "git_reclone: ERROR — could not create a temporary directory in $parent"
    return 1
  }

  echo "time git clone -b ${branch} --depth=1 ${url} ${newdir}/${name}"
  time git clone -b "$branch" --depth=1 "$url" "${newdir}/${name}"
  clone_rc=$?
  if [ "$clone_rc" -ne 0 ]; then
    rm -rf "${newdir:?}/${name}"
    echo "time git clone -b ${branch} --depth=1 ${url} ${newdir}/${name}"
    time git clone -b "$branch" --depth=1 "$url" "${newdir}/${name}"
    clone_rc=$?
  fi
  # git older than 1.7.10 clones the default branch when <branchname> does not
  # exist, and -b also takes a tag name
  if [ "$clone_rc" -eq 0 ] && [ "$(cd "${newdir}/${name}" && git rev-parse --abbrev-ref HEAD 2>/dev/null)" != "$branch" ]; then
    echo "git_reclone: ERROR — $branch is not a branch of $url"
    clone_rc=1
  fi
  if [ "$clone_rc" -ne 0 ] || [ ! -s "${newdir}/${name}/centmin.sh" ] || ! bash -n "${newdir}/${name}/centmin.sh"; then
    echo "git_reclone: ERROR — git clone of the $branch branch failed or is incomplete"
    echo "  $workdir was left as it was"
    rm -rf "$newdir"
    return 1
  fi

  prev="${workdir}-prev-$(date +%Y%m%d-%H%M%S)"
  if [ -e "$workdir" ] || [ -L "$workdir" ]; then
    if [ -e "$prev" ] || [ -L "$prev" ] || ! mv -T "$workdir" "$prev"; then
      echo "git_reclone: ERROR — could not move $workdir to $prev"
      echo "  $workdir was left as it was"
      rm -rf "$newdir"
      return 1
    fi
  else
    prev=
  fi
  if ! mv -T "${newdir}/${name}" "$workdir"; then
    echo "git_reclone: ERROR — could not move the new code base to $workdir"
    if [ -n "$prev" ] && mv -T "$prev" "$workdir"; then
      echo "  $workdir was left as it was"
    elif [ -n "$prev" ]; then
      echo "  the previous code base is at $prev"
    fi
    rm -rf "$newdir"
    return 1
  fi
  rm -rf "$newdir"

  if [ -n "$prev" ]; then
    # keep one previous tree: remove only exact <name>-prev-YYYYMMDD-HHMMSS
    # directories next to <workdir>. If <workdir> was a symlink, it may point to
    # one of them, so remove none.
    for d in "${workdir}"-prev-*; do
      [ -L "$prev" ] && break
      [ "$d" = "$prev" ] && continue
      [[ "${d##*/}" =~ ^"${name}"-prev-[0-9]{8}-[0-9]{6}$ ]] || continue
      if [ -d "$d" ] && [ ! -L "$d" ]; then
        rm -rf "$d"
      fi
    done
    echo "Previous code base kept at $prev"
  fi

  return 0
}
