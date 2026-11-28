# Protect the executable/module pair while installing an opt-in FPM build.
# The caller has already smoke-tested the candidate in a private FPM pool.
# The backup is deliberately independent of the source directory and its cleanup.
cmm_php_optimized_install() (
    set -o pipefail
    local fpm=/usr/local/sbin/php-fpm cli=/usr/local/bin/php cgi=/usr/local/bin/php-cgi
    local extdir old_extdir backup temp_path src dst name idx output expected
    local armed=n old_count=0 strip_install=n
    local -a targets previous load_args
    local logdir=${CENTMINLOGDIR:?Missing Centmin Mod log directory}

    [[ -x sapi/fpm/php-fpm && -f scripts/php-config && -d "$logdir" ]] || return 1
    extdir=$(sh scripts/php-config --extension-dir) || return 1
    # A Centmin Mod install publishes beneath /usr/local. Refuse an unexpected
    # target rather than backing up or replacing an unrelated system file.
    [[ "$extdir" =~ ^/usr/local/lib(64)?/php/extensions/[a-zA-Z0-9_-]+$ ]] || {
        echo "PHP install guard: unsupported extension directory: $extdir" >&2
        return 1
    }
    targets=("$fpm" "$cli" "$cgi" /usr/local/bin/php-config /usr/local/bin/phpize)
    if [[ "${STRIPPHP:-n}" = [yY] && "${PHPDEBUGMODE:-n}" != [yY] ]]; then
        strip_install=y
        targets+=("$cli-b4strip" "$cgi-b4strip" "$fpm-b4strip")
    fi
    if [[ -f modules/opcache.so ]]; then
        targets+=("$extdir/opcache.so")
        load_args=(-d "zend_extension=$extdir/opcache.so")
    fi
    # Also retain the matching module for the *previous* FPM across ABI changes.
    if [[ -x /usr/local/bin/php-config ]]; then
        old_extdir=$(/usr/local/bin/php-config --extension-dir) || return 1
        [[ "$old_extdir" =~ ^/usr/local/lib(64)?/php/extensions/[a-zA-Z0-9_-]+$ ]] || return 1
        if [[ "$old_extdir" != "$extdir" && -f "$old_extdir/opcache.so" ]]; then
            targets+=("$old_extdir/opcache.so")
        fi
    fi
    exec 8>"$logdir/php-optimized-install.lock" || return 1
    flock -n 8 || { echo 'Another optimized PHP install is in progress.' >&2; return 1; }
    backup=$(mktemp -d "$logdir/php-previous-pair.XXXXXXXX") || return 1

    # Restore using rename so live workers keep their mapped executable pages.
    # Called by the EXIT trap.
    # shellcheck disable=SC2329
    restore_pair() {
        local failed=0
        for idx in "${!targets[@]}"; do
            dst=${targets[idx]}
            if [[ "${previous[idx]}" = y ]]; then
                temp_path=$(mktemp "${dst}.restore.XXXXXXXX") || { failed=1; continue; }
                if ! cp --preserve=all -- "$backup/$idx" "$temp_path" || ! mv -fT -- "$temp_path" "$dst"; then
                    rm -f -- "$temp_path"
                    failed=1
                fi
            elif [[ -e "$dst" || -L "$dst" ]]; then
                rm -f -- "$dst" || failed=1
            fi
        done
        return "$failed"
    }
    # shellcheck disable=SC2329
    install_exit() {
        local status=$?
        trap - EXIT HUP INT TERM
        if [[ "$armed" = y ]]; then
            if restore_pair; then
                echo "PHP install guard: installation failed; restored previous PHP executables and OPcache. Backup: $backup" >&2
            else
                echo "PHP install guard: rollback incomplete. Inspect $backup/paths before restarting PHP-FPM." >&2
            fi
            [[ "$status" -ne 0 ]] || status=1
        elif [[ "$old_count" -eq 0 ]]; then
            rm -rf -- "$backup"
        fi
        exit "$status"
    }
    trap install_exit EXIT
    trap 'exit 129' HUP
    trap 'exit 130' INT
    trap 'exit 143' TERM
    for idx in "${!targets[@]}"; do
        dst=${targets[idx]}
        if [[ -L "$dst" || ( -e "$dst" && ! -f "$dst" ) ]]; then
            echo "PHP install guard: unsupported target $dst" >&2
            return 1
        fi
        previous[idx]=n
        if [[ -f "$dst" ]]; then
            cp --preserve=all -- "$dst" "$backup/$idx" || return 1
            previous[idx]=y
            old_count=$((old_count + 1))
        fi
        printf '%s\t%s\t%s\n' "$idx" "${previous[idx]}" "$dst" >> "$backup/paths" || return 1
    done

    armed=y
    make install || return $?
    if [[ "$strip_install" = y ]]; then
        for dst in "$cli" "$cgi" "$fpm"; do
            [[ "$dst" = "$cgi" && ! -f "$dst" ]] && continue
            cp -af -- "$dst" "$dst-b4strip" && strip_php_binary "$dst" || return 1
        done
    fi

    # A BOLT rewrite may reuse the original build ID. Accept only the complete
    # validated artifact or the exact output of stripping that artifact.
    for name in fpm opcache; do
        if [[ "$name" = fpm ]]; then
            src=sapi/fpm/php-fpm; dst=$fpm
        else
            [[ -f modules/opcache.so ]] || continue
            src=modules/opcache.so; dst="$extdir/opcache.so"
        fi
        cmp -s -- "$src" "$dst" && continue
        expected="$backup/$name.expected-stripped"
        if ! strip -s -o "$expected" "$src" || ! cmp -s -- "$expected" "$dst"; then
            echo "PHP install guard: installed $name differs from validated build." >&2
            return 1
        fi
        rm -f -- "$expected" || return 1
    done
    output=$("$fpm" -n "${load_args[@]}" -v 2>&1) || return 1
    [[ "$output" = *'fpm-fcgi'* && "$output" = *'Zend OPcache'* && "$output" != *'Unable to load'* ]] || {
        echo 'PHP install guard: installed FPM/OPcache pair failed its load check.' >&2
        return 1
    }
    armed=n
    [[ "$old_count" -eq 0 ]] || echo "Previous PHP executables and matching OPcache: $backup/paths"
)
