imagick_php_patches() {
  echo "imagick patch routine: PHPMVER=$PHPMVER"
  echo "imagick patch routine: PHPMUVER=$PHPMUVER"
  echo "imagick patch routine: PHPVER_ID=$PHPVER_ID"
  if [[ "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80500' ]]; then
    # Define the new patch for imagick PHP 8.4 support
    IMAGICK_PATCH="php84-remove-strtolower.patch"
    echo "$CUR_DIR/patches/imagick/$IMAGICK_PATCH"
    if [ -f "$CUR_DIR/patches/imagick/$IMAGICK_PATCH" ]; then
      echo
      echo "Patching imagick for PHP 8.4 support"
      cp -a "$CUR_DIR/patches/imagick/$IMAGICK_PATCH" "$IMAGICK_PATCH"
      dos2unix "$IMAGICK_PATCH"

      # Attempt to apply the patch
      if patch -p1 < "$IMAGICK_PATCH"; then
        echo "Patch applied successfully for imagick PHP 8.4 support"
      else
        echo "Patching failed for imagick PHP 8.4 support"
        # Create a temporary file to store list of patched files
        temp_file=$(mktemp)

        # Extract the filenames from the patch to determine which files to restore
        grep -oP '(?<=\+\+\+ )[^\s]+' "$IMAGICK_PATCH" > "$temp_file"

        # Read each file from the temporary file and restore the original if patch failed
        while read -r file; do
          # Remove any 'b/' or other prefixes from the filename
          file=$(echo "$file" | sed 's/b\///')
          
          # Check if the original (.orig) and reject (.rej) files exist, and restore them if needed
          if [[ -f "$file.orig" && -f "$file.rej" ]]; then
            echo "Restoring original file: $file"
            mv -f "$file.orig" "$file"
            rm "$file.rej"
          fi
        done < "$temp_file"

        # Remove the temporary file
        rm "$temp_file"
      fi
    else
      echo "$IMAGICK_PATCH patch file already applied or not available"
    fi
  else
    echo "skipped imagick_php_patches function"
  fi
}

# Succeeds when a failed EOL backport patch only rejected NEWS hunks: patch
# exited 1, NEWS.rej is the only reject and no hunk was skipped or reversed.
# NEWS is not compiled, so the build can continue with the code hunks applied.
php_patch_news_only_reject() {
  local patch_file="$1" patch_rc="$2" patch_out="$3" file news_reject=n
  [[ "$patch_rc" -eq 1 ]] || return 1
  if grep -qiE "can't find file to patch|Skipping patch|hunks? ignored|Reversed" <<< "$patch_out"; then
    return 1
  fi
  while read -r file; do
    file=$(echo "$file" | sed 's/b\///')
    if [[ -f "$file.rej" ]]; then
      [[ "$file" = 'NEWS' ]] || return 1
      news_reject=y
    fi
  done < <(grep -oP '(?<=\+\+\+ )[^\s]+' "$patch_file")
  [[ "$news_reject" = 'y' ]]
}

# CentOS 7 compat shims for PHP 8.4+ sources (content-based, so each one stops
# applying once upstream changes the code):
# - ext/pdo_sqlite/pdo_sqlite.c: Pdo\Sqlite::loadExtension() uses
#   SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION (SQLite 3.13+) while configure accepts
#   SQLite 3.7.17; without the constant, use sqlite3_enable_load_extension() as
#   ext/sqlite3 does
# - ext/ffi/ffi.c: glibc 2.17 bits/string2.h makes strncmp() a 3-argument macro
#   when optimizing, so strncmp(p, ZEND_STRL("...")) fails to build; (strncmp)
#   calls the function instead
php_el7_src_shims() {
  local src="$1" f calls fixed
  f="${src}/ext/pdo_sqlite/pdo_sqlite.c"
  if [[ -f "$f" ]] && grep -q 'SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION' "$f" && ! grep -q '#ifdef SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION' "$f"; then
    calls=$(grep -cE '^[[:space:]]*sqlite3_db_config\(sqlite_handle, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, [01], NULL\);' "$f")
    sed -i -E 's/^([[:space:]]*)sqlite3_db_config\(sqlite_handle, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, ([01]), NULL\);/#ifdef SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION\n&\n#else\n\1sqlite3_enable_load_extension(sqlite_handle, \2);\n#endif/' "$f"
    fixed=$(grep -c 'sqlite3_enable_load_extension(sqlite_handle' "$f")
    if [[ "$calls" -gt 0 && "$fixed" -eq "$calls" ]]; then
      echo "Applied CentOS 7 pdo_sqlite SQLite 3.7.17 shim (${calls} calls)."
    else
      echo "Warning: pdo_sqlite.c load extension calls not in the expected form, SQLite 3.7.17 shim not applied."
    fi
  fi
  f="${src}/ext/ffi/ffi.c"
  if [[ -f "$f" ]] && grep -qE '\bstrncmp\([A-Za-z_][A-Za-z0-9_]*, ZEND_STRL\(' "$f"; then
    calls=$(grep -cE '\bstrncmp\([A-Za-z_][A-Za-z0-9_]*, ZEND_STRL\(' "$f")
    sed -i -E 's/\bstrncmp\(([A-Za-z_][A-Za-z0-9_]*), ZEND_STRL\(/(strncmp)(\1, ZEND_STRL(/g' "$f"
    echo "Applied CentOS 7 ffi strncmp macro shim (${calls} lines)."
  fi
}

php_patches() {
  {
  if [[ "$PHP_PATCH" = [yY] ]]; then
    if [[ "$PHPMUVER" = 5.3 ]]; then
      # patch PHP 5.3 source tarballs
      # https://bugs.php.net/bug.php?id=48795
      # https://community.centminmod.com/posts/63882/
      # pushd ../
      if [ ! -f php53.patch ]; then
        cp -a $CUR_DIR/patches/php/php53.patch php53.patch || { patch_status=$?; rm -f php53.patch; exit "$patch_status"; }
        patch < php53.patch || { patch_status=$?; rm -f php53.patch; exit "$patch_status"; }
      fi
      # popd
    fi
    if [[ "$PHPMUVER" = '5.4' || "$PHPMVER" = '5.4' ]]; then
      # backport security bug patch from PHP 7.4.30 to 
      # PHP 5.4 bug #81719 https://bugs.php.net/bug.php?id=81719
      if [ ! -f php54-81719.patch ]; then
        echo
        echo "patching PHP 5.4 for bug #81719"
        echo "https://bugs.php.net/bug.php?id=81719"
        echo
        cp -a $CUR_DIR/patches/php/php54-81719.patch php54-81719.patch || { patch_status=$?; rm -f php54-81719.patch; exit "$patch_status"; }
        dos2unix php54-81719.patch || { patch_status=$?; rm -f php54-81719.patch; exit "$patch_status"; }
        patch -p1 < php54-81719.patch || { patch_status=$?; rm -f php54-81719.patch; exit "$patch_status"; }
      fi
    fi
    if [[ "$PHPMUVER" = '5.5' || "$PHPMVER" = '5.5' ]]; then
      # backport security bug patch from PHP 7.4.30 to 
      # PHP 5.5 bug #81719 https://bugs.php.net/bug.php?id=81719
      if [ ! -f php55-81719.patch ]; then
        echo
        echo "patching PHP 5.5 for bug #81719"
        echo "https://bugs.php.net/bug.php?id=81719"
        echo
        cp -a $CUR_DIR/patches/php/php55-81719.patch php55-81719.patch || { patch_status=$?; rm -f php55-81719.patch; exit "$patch_status"; }
        dos2unix php55-81719.patch || { patch_status=$?; rm -f php55-81719.patch; exit "$patch_status"; }
        patch -p1 < php55-81719.patch || { patch_status=$?; rm -f php55-81719.patch; exit "$patch_status"; }
      fi
    fi
    if [[ "$PHPMUVER" = '5.6' || "$PHPMVER" = '5.6' ]]; then
      # backport security bug patch from PHP 7.1.27 to 
      # PHP 5.6 bug #77540 https://bugs.php.net/bug.php?id=77540
      if [ ! -f php5640-77540.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77540"
        echo "https://bugs.php.net/bug.php?id=77540"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77540.patch php5640-77540.patch || { patch_status=$?; rm -f php5640-77540.patch; exit "$patch_status"; }
        dos2unix php5640-77540.patch || { patch_status=$?; rm -f php5640-77540.patch; exit "$patch_status"; }
        patch -p1 < php5640-77540.patch || { patch_status=$?; rm -f php5640-77540.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77563 https://bugs.php.net/bug.php?id=77563
      if [ ! -f php5640-77563.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77563"
        echo "https://bugs.php.net/bug.php?id=77563"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77563.patch php5640-77563.patch || { patch_status=$?; rm -f php5640-77563.patch; exit "$patch_status"; }
        dos2unix php5640-77563.patch || { patch_status=$?; rm -f php5640-77563.patch; exit "$patch_status"; }
        patch -p1 < php5640-77563.patch || { patch_status=$?; rm -f php5640-77563.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77630 https://bugs.php.net/bug.php?id=77630
      if [ ! -f php5640-77630.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77630"
        echo "https://bugs.php.net/bug.php?id=77630"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77630.patch php5640-77630.patch || { patch_status=$?; rm -f php5640-77630.patch; exit "$patch_status"; }
        dos2unix php5640-77630.patch || { patch_status=$?; rm -f php5640-77630.patch; exit "$patch_status"; }
        patch -p1 < php5640-77630.patch || { patch_status=$?; rm -f php5640-77630.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #76846 https://bugs.php.net/bug.php?id=76846
      if [ ! -f php5640-76846.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #76846"
        echo "https://bugs.php.net/bug.php?id=76846"
        echo
        cp -a $CUR_DIR/patches/php/php5640-76846.patch php5640-76846.patch || { patch_status=$?; rm -f php5640-76846.patch; exit "$patch_status"; }
        dos2unix php5640-76846.patch || { patch_status=$?; rm -f php5640-76846.patch; exit "$patch_status"; }
        patch -p1 < php5640-76846.patch || { patch_status=$?; rm -f php5640-76846.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77753 https://bugs.php.net/bug.php?id=77753
      if [ ! -f php5640-77753.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77753"
        echo "https://bugs.php.net/bug.php?id=77753"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77753.patch php5640-77753.patch || { patch_status=$?; rm -f php5640-77753.patch; exit "$patch_status"; }
        dos2unix php5640-77753.patch || { patch_status=$?; rm -f php5640-77753.patch; exit "$patch_status"; }
        patch -p1 < php5640-77753.patch || { patch_status=$?; rm -f php5640-77753.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77831 https://bugs.php.net/bug.php?id=77831
      if [ ! -f php5640-77831.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77831"
        echo "https://bugs.php.net/bug.php?id=77831"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77831.patch php5640-77831.patch || { patch_status=$?; rm -f php5640-77831.patch; exit "$patch_status"; }
        dos2unix php5640-77831.patch || { patch_status=$?; rm -f php5640-77831.patch; exit "$patch_status"; }
        patch -p1 < php5640-77831.patch || { patch_status=$?; rm -f php5640-77831.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 Backported from 7.1.28 added sqlite3.defensive INI directive
      if [ ! -f php5640-sqlite3-defensive.patch ]; then
        echo
        echo "patching PHP 5.6 for php5640-sqlite3-defensive patch"
        echo
        cp -a $CUR_DIR/patches/php/php5640-sqlite3-defensive.patch php5640-sqlite3-defensive.patch || { patch_status=$?; rm -f php5640-sqlite3-defensive.patch; exit "$patch_status"; }
        dos2unix php5640-sqlite3-defensive.patch || { patch_status=$?; rm -f php5640-sqlite3-defensive.patch; exit "$patch_status"; }
        patch -p1 < php5640-sqlite3-defensive.patch || { patch_status=$?; rm -f php5640-sqlite3-defensive.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77950 https://bugs.php.net/bug.php?id=77950
      if [ ! -f php5640-77950.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77950"
        echo "https://bugs.php.net/bug.php?id=77950"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77950.patch php5640-77950.patch || { patch_status=$?; rm -f php5640-77950.patch; exit "$patch_status"; }
        dos2unix php5640-77950.patch || { patch_status=$?; rm -f php5640-77950.patch; exit "$patch_status"; }
        patch -p1 < php5640-77950.patch || { patch_status=$?; rm -f php5640-77950.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77967 https://bugs.php.net/bug.php?id=77967
      if [ ! -f php5640-77967.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77967"
        echo "https://bugs.php.net/bug.php?id=77967"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77967.patch php5640-77967.patch || { patch_status=$?; rm -f php5640-77967.patch; exit "$patch_status"; }
        dos2unix php5640-77967.patch || { patch_status=$?; rm -f php5640-77967.patch; exit "$patch_status"; }
        patch -p1 < php5640-77967.patch || { patch_status=$?; rm -f php5640-77967.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77988 https://bugs.php.net/bug.php?id=77988
      if [ ! -f php5640-77988.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77988"
        echo "https://bugs.php.net/bug.php?id=77988"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77988.patch php5640-77988.patch || { patch_status=$?; rm -f php5640-77988.patch; exit "$patch_status"; }
        dos2unix php5640-77988.patch || { patch_status=$?; rm -f php5640-77988.patch; exit "$patch_status"; }
        patch -p1 < php5640-77988.patch || { patch_status=$?; rm -f php5640-77988.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78069 https://bugs.php.net/bug.php?id=78069
      if [ ! -f php5640-78069.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78069"
        echo "https://bugs.php.net/bug.php?id=78069"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78069.patch php5640-78069.patch || { patch_status=$?; rm -f php5640-78069.patch; exit "$patch_status"; }
        dos2unix php5640-78069.patch || { patch_status=$?; rm -f php5640-78069.patch; exit "$patch_status"; }
        patch -p1 < php5640-78069.patch || { patch_status=$?; rm -f php5640-78069.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77919 https://bugs.php.net/bug.php?id=77919
      if [ ! -f php5640-77919.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77919"
        echo "https://bugs.php.net/bug.php?id=77919"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77919.patch php5640-77919.patch || { patch_status=$?; rm -f php5640-77919.patch; exit "$patch_status"; }
        dos2unix php5640-77919.patch || { patch_status=$?; rm -f php5640-77919.patch; exit "$patch_status"; }
        patch -p1 < php5640-77919.patch || { patch_status=$?; rm -f php5640-77919.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78222 https://bugs.php.net/bug.php?id=78222
      if [ ! -f php5640-78222.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78222"
        echo "https://bugs.php.net/bug.php?id=78222"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78222.patch php5640-78222.patch || { patch_status=$?; rm -f php5640-78222.patch; exit "$patch_status"; }
        dos2unix php5640-78222.patch || { patch_status=$?; rm -f php5640-78222.patch; exit "$patch_status"; }
        patch -p1 < php5640-78222.patch || { patch_status=$?; rm -f php5640-78222.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78256 https://bugs.php.net/bug.php?id=78256
      if [ ! -f php5640-78256.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78256"
        echo "https://bugs.php.net/bug.php?id=78256"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78256.patch php5640-78256.patch || { patch_status=$?; rm -f php5640-78256.patch; exit "$patch_status"; }
        dos2unix php5640-78256.patch || { patch_status=$?; rm -f php5640-78256.patch; exit "$patch_status"; }
        patch -p1 < php5640-78256.patch || { patch_status=$?; rm -f php5640-78256.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #75457 https://bugs.php.net/bug.php?id=75457
      if [ ! -f php5640-75457.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #75457"
        echo "https://bugs.php.net/bug.php?id=75457"
        echo
        cp -a $CUR_DIR/patches/php/php5640-75457.patch php5640-75457.patch || { patch_status=$?; rm -f php5640-75457.patch; exit "$patch_status"; }
        dos2unix php5640-75457.patch || { patch_status=$?; rm -f php5640-75457.patch; exit "$patch_status"; }
        patch -p1 < php5640-75457.patch || { patch_status=$?; rm -f php5640-75457.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78380 https://bugs.php.net/bug.php?id=78380
      if [ ! -f php5640-78380.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78380"
        echo "https://bugs.php.net/bug.php?id=78380"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78380.patch php5640-78380.patch || { patch_status=$?; rm -f php5640-78380.patch; exit "$patch_status"; }
        dos2unix php5640-78380.patch || { patch_status=$?; rm -f php5640-78380.patch; exit "$patch_status"; }
        patch -p1 < php5640-78380.patch || { patch_status=$?; rm -f php5640-78380.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78599 https://bugs.php.net/bug.php?id=78599
      if [ ! -f php5640-78599.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78599"
        echo "https://bugs.php.net/bug.php?id=78599"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78599.patch php5640-78599.patch || { patch_status=$?; rm -f php5640-78599.patch; exit "$patch_status"; }
        dos2unix php5640-78599.patch || { patch_status=$?; rm -f php5640-78599.patch; exit "$patch_status"; }
        patch -p1 < php5640-78599.patch || { patch_status=$?; rm -f php5640-78599.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78862 https://bugs.php.net/bug.php?id=78862
      if [ ! -f php5640-78862.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78862"
        echo "https://bugs.php.net/bug.php?id=78862"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78862.patch php5640-78862.patch || { patch_status=$?; rm -f php5640-78862.patch; exit "$patch_status"; }
        dos2unix php5640-78862.patch || { patch_status=$?; rm -f php5640-78862.patch; exit "$patch_status"; }
        patch -p1 < php5640-78862.patch || { patch_status=$?; rm -f php5640-78862.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78863 https://bugs.php.net/bug.php?id=78863
      if [ ! -f php5640-78863.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78863"
        echo "https://bugs.php.net/bug.php?id=78863"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78863.patch php5640-78863.patch || { patch_status=$?; rm -f php5640-78863.patch; exit "$patch_status"; }
        dos2unix php5640-78863.patch || { patch_status=$?; rm -f php5640-78863.patch; exit "$patch_status"; }
        patch -p1 < php5640-78863.patch || { patch_status=$?; rm -f php5640-78863.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78793 https://bugs.php.net/bug.php?id=78793
      if [ ! -f php5640-78793.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78793"
        echo "https://bugs.php.net/bug.php?id=78793"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78793.patch php5640-78793.patch || { patch_status=$?; rm -f php5640-78793.patch; exit "$patch_status"; }
        dos2unix php5640-78793.patch || { patch_status=$?; rm -f php5640-78793.patch; exit "$patch_status"; }
        patch -p1 < php5640-78793.patch || { patch_status=$?; rm -f php5640-78793.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78878 https://bugs.php.net/bug.php?id=78878
      if [ ! -f php5640-78878.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78878"
        echo "https://bugs.php.net/bug.php?id=78878"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78878.patch php5640-78878.patch || { patch_status=$?; rm -f php5640-78878.patch; exit "$patch_status"; }
        dos2unix php5640-78878.patch || { patch_status=$?; rm -f php5640-78878.patch; exit "$patch_status"; }
        patch -p1 < php5640-78878.patch || { patch_status=$?; rm -f php5640-78878.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78910 https://bugs.php.net/bug.php?id=78910
      if [ ! -f php5640-78910.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78910"
        echo "https://bugs.php.net/bug.php?id=78910"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78910.patch php5640-78910.patch || { patch_status=$?; rm -f php5640-78910.patch; exit "$patch_status"; }
        dos2unix php5640-78910.patch || { patch_status=$?; rm -f php5640-78910.patch; exit "$patch_status"; }
        patch -p1 < php5640-78910.patch || { patch_status=$?; rm -f php5640-78910.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79037 https://bugs.php.net/bug.php?id=79037
      if [ ! -f php5640-79037.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79037"
        echo "https://bugs.php.net/bug.php?id=79037"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79037.patch php5640-79037.patch || { patch_status=$?; rm -f php5640-79037.patch; exit "$patch_status"; }
        dos2unix php5640-79037.patch || { patch_status=$?; rm -f php5640-79037.patch; exit "$patch_status"; }
        patch -p1 < php5640-79037.patch || { patch_status=$?; rm -f php5640-79037.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79099 https://bugs.php.net/bug.php?id=79099
      if [ ! -f php5640-79099.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79099"
        echo "https://bugs.php.net/bug.php?id=79099"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79099.patch php5640-79099.patch || { patch_status=$?; rm -f php5640-79099.patch; exit "$patch_status"; }
        dos2unix php5640-79099.patch || { patch_status=$?; rm -f php5640-79099.patch; exit "$patch_status"; }
        patch -p1 < php5640-79099.patch || { patch_status=$?; rm -f php5640-79099.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79082 https://bugs.php.net/bug.php?id=79082
      if [ ! -f php5640-79082.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79082"
        echo "https://bugs.php.net/bug.php?id=79082"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79082.patch php5640-79082.patch || { patch_status=$?; rm -f php5640-79082.patch; exit "$patch_status"; }
        dos2unix php5640-79082.patch || { patch_status=$?; rm -f php5640-79082.patch; exit "$patch_status"; }
        patch -p1 < php5640-79082.patch || { patch_status=$?; rm -f php5640-79082.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79221 https://bugs.php.net/bug.php?id=79221
      if [ ! -f php5640-79221.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79221"
        echo "https://bugs.php.net/bug.php?id=79221"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79221.patch php5640-79221.patch || { patch_status=$?; rm -f php5640-79221.patch; exit "$patch_status"; }
        dos2unix php5640-79221.patch || { patch_status=$?; rm -f php5640-79221.patch; exit "$patch_status"; }
        patch -p1 < php5640-79221.patch || { patch_status=$?; rm -f php5640-79221.patch; exit "$patch_status"; }
      fi
      # php-openssl-cert
      if [ ! -f php5640-php-openssl-cert.patch ]; then
        echo
        echo "patching PHP 5.6 for openssl test certs update"
        echo
        cp -a $CUR_DIR/patches/php/php5640-php-openssl-cert.patch php5640-php-openssl-cert.patch || { patch_status=$?; rm -f php5640-php-openssl-cert.patch; exit "$patch_status"; }
        dos2unix php5640-php-openssl-cert.patch || { patch_status=$?; rm -f php5640-php-openssl-cert.patch; exit "$patch_status"; }
        patch -p1 < php5640-php-openssl-cert.patch || { patch_status=$?; rm -f php5640-php-openssl-cert.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79282 https://bugs.php.net/bug.php?id=79282
      if [ ! -f php5640-79282.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79282"
        echo "https://bugs.php.net/bug.php?id=79282"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79282.patch php5640-79282.patch || { patch_status=$?; rm -f php5640-79282.patch; exit "$patch_status"; }
        dos2unix php5640-79282.patch || { patch_status=$?; rm -f php5640-79282.patch; exit "$patch_status"; }
        patch -p1 < php5640-79282.patch || { patch_status=$?; rm -f php5640-79282.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79329 https://bugs.php.net/bug.php?id=79329
      if [ ! -f php5640-79329.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79329"
        echo "https://bugs.php.net/bug.php?id=79329"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79329.patch php5640-79329.patch || { patch_status=$?; rm -f php5640-79329.patch; exit "$patch_status"; }
        dos2unix php5640-79329.patch || { patch_status=$?; rm -f php5640-79329.patch; exit "$patch_status"; }
        patch -p1 < php5640-79329.patch || { patch_status=$?; rm -f php5640-79329.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79330 https://bugs.php.net/bug.php?id=79330
      if [ ! -f php5640-79330.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79330"
        echo "https://bugs.php.net/bug.php?id=79330"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79330.patch php5640-79330.patch || { patch_status=$?; rm -f php5640-79330.patch; exit "$patch_status"; }
        dos2unix php5640-79330.patch || { patch_status=$?; rm -f php5640-79330.patch; exit "$patch_status"; }
        patch -p1 < php5640-79330.patch || { patch_status=$?; rm -f php5640-79330.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79465 https://bugs.php.net/bug.php?id=79465
      if [ ! -f php5640-79465.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79465"
        echo "https://bugs.php.net/bug.php?id=79465"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79465.patch php5640-79465.patch || { patch_status=$?; rm -f php5640-79465.patch; exit "$patch_status"; }
        dos2unix php5640-79465.patch || { patch_status=$?; rm -f php5640-79465.patch; exit "$patch_status"; }
        patch -p1 < php5640-79465.patch || { patch_status=$?; rm -f php5640-79465.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #78875 https://bugs.php.net/bug.php?id=78875
      # PHP 5.6 bug #78876 https://bugs.php.net/bug.php?id=78876
      if [ ! -f php5640-78875.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #78875"
        echo "https://bugs.php.net/bug.php?id=78875"
        echo
        cp -a $CUR_DIR/patches/php/php5640-78875.patch php5640-78875.patch || { patch_status=$?; rm -f php5640-78875.patch; exit "$patch_status"; }
        dos2unix php5640-78875.patch || { patch_status=$?; rm -f php5640-78875.patch; exit "$patch_status"; }
        patch -p1 < php5640-78875.patch || { patch_status=$?; rm -f php5640-78875.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79797 https://bugs.php.net/bug.php?id=79797
      if [ ! -f php5640-79797.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79797"
        echo "https://bugs.php.net/bug.php?id=79797"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79797.patch php5640-79797.patch || { patch_status=$?; rm -f php5640-79797.patch; exit "$patch_status"; }
        dos2unix php5640-79797.patch || { patch_status=$?; rm -f php5640-79797.patch; exit "$patch_status"; }
        patch -p1 < php5640-79797.patch || { patch_status=$?; rm -f php5640-79797.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79877 https://bugs.php.net/bug.php?id=79877
      if [ ! -f php5640-79877.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79877"
        echo "https://bugs.php.net/bug.php?id=79877"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79877.patch php5640-79877.patch || { patch_status=$?; rm -f php5640-79877.patch; exit "$patch_status"; }
        dos2unix php5640-79877.patch || { patch_status=$?; rm -f php5640-79877.patch; exit "$patch_status"; }
        patch -p1 < php5640-79877.patch || { patch_status=$?; rm -f php5640-79877.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79699 https://bugs.php.net/bug.php?id=79699
      if [ ! -f php5640-79699.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79699"
        echo "https://bugs.php.net/bug.php?id=79699"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79699.patch php5640-79699.patch || { patch_status=$?; rm -f php5640-79699.patch; exit "$patch_status"; }
        dos2unix php5640-79699.patch || { patch_status=$?; rm -f php5640-79699.patch; exit "$patch_status"; }
        patch -p1 < php5640-79699.patch || { patch_status=$?; rm -f php5640-79699.patch; exit "$patch_status"; }
      fi
      if [[ ! -f php5640-mysqlnd-fix.patch && "$PHP_MYSQLND_PATCH_FIX" = [yY] ]]; then
        echo
        echo "patching PHP 7.0.33 backport mysqlnd fix from PHP 7.3 for MariaDB issue https://jira.mariadb.org/browse/MDEV-24121"
        echo
        cp -a $CUR_DIR/patches/php/php5640-mysqlnd-fix.patch php5640-mysqlnd-fix.patch || { patch_status=$?; rm -f php5640-mysqlnd-fix.patch; exit "$patch_status"; }
        dos2unix php5640-mysqlnd-fix.patch || { patch_status=$?; rm -f php5640-mysqlnd-fix.patch; exit "$patch_status"; }
        patch -p1 < php5640-mysqlnd-fix.patch || { patch_status=$?; rm -f php5640-mysqlnd-fix.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #77423 https://bugs.php.net/bug.php?id=77423
      if [ ! -f php5640-77423.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #77423"
        echo "https://bugs.php.net/bug.php?id=77423"
        echo
        cp -a $CUR_DIR/patches/php/php5640-77423.patch php5640-77423.patch || { patch_status=$?; rm -f php5640-77423.patch; exit "$patch_status"; }
        dos2unix php5640-77423.patch || { patch_status=$?; rm -f php5640-77423.patch; exit "$patch_status"; }
        patch -p1 < php5640-77423.patch || { patch_status=$?; rm -f php5640-77423.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #80672 https://bugs.php.net/bug.php?id=80672
      if [ ! -f php5640-80672.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #80672"
        echo "https://bugs.php.net/bug.php?id=80672"
        echo
        cp -a $CUR_DIR/patches/php/php5640-80672.patch php5640-80672.patch || { patch_status=$?; rm -f php5640-80672.patch; exit "$patch_status"; }
        dos2unix php5640-80672.patch || { patch_status=$?; rm -f php5640-80672.patch; exit "$patch_status"; }
        patch -p1 < php5640-80672.patch || { patch_status=$?; rm -f php5640-80672.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #80710 https://bugs.php.net/bug.php?id=80710
      if [ ! -f php5640-80710.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #80710"
        echo "https://bugs.php.net/bug.php?id=80710"
        echo
        cp -a $CUR_DIR/patches/php/php5640-80710.patch php5640-80710.patch || { patch_status=$?; rm -f php5640-80710.patch; exit "$patch_status"; }
        dos2unix php5640-80710.patch || { patch_status=$?; rm -f php5640-80710.patch; exit "$patch_status"; }
        patch -p1 < php5640-80710.patch || { patch_status=$?; rm -f php5640-80710.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #80710 fix: check imap_mail_compose() keys after reading them
      if [ ! -f php5640-80710-keys.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #80710 imap_mail_compose() key checks"
        echo "https://bugs.php.net/bug.php?id=80710"
        echo
        cp -a $CUR_DIR/patches/php/php5640-80710-keys.patch php5640-80710-keys.patch || { patch_status=$?; rm -f php5640-80710-keys.patch; exit "$patch_status"; }
        dos2unix php5640-80710-keys.patch || { patch_status=$?; rm -f php5640-80710-keys.patch; exit "$patch_status"; }
        patch -p1 < php5640-80710-keys.patch || { patch_status=$?; rm -f php5640-80710-keys.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81122 https://bugs.php.net/bug.php?id=81122
      if [ ! -f php5640-81122.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81122"
        echo "https://bugs.php.net/bug.php?id=81122"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81122.patch php5640-81122.patch || { patch_status=$?; rm -f php5640-81122.patch; exit "$patch_status"; }
        dos2unix php5640-81122.patch || { patch_status=$?; rm -f php5640-81122.patch; exit "$patch_status"; }
        patch -p1 < php5640-81122.patch || { patch_status=$?; rm -f php5640-81122.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #76488 https://bugs.php.net/bug.php?id=76488
      if [ ! -f php5640-76488.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #76488"
        echo "https://bugs.php.net/bug.php?id=76488"
        echo
        cp -a $CUR_DIR/patches/php/php5640-76488.patch php5640-76488.patch || { patch_status=$?; rm -f php5640-76488.patch; exit "$patch_status"; }
        dos2unix php5640-76488.patch || { patch_status=$?; rm -f php5640-76488.patch; exit "$patch_status"; }
        patch -p1 < php5640-76488.patch || { patch_status=$?; rm -f php5640-76488.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81211 https://bugs.php.net/bug.php?id=81211
      if [ ! -f php5640-81211.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81211"
        echo "https://bugs.php.net/bug.php?id=81211"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81211.patch php5640-81211.patch || { patch_status=$?; rm -f php5640-81211.patch; exit "$patch_status"; }
        dos2unix php5640-81211.patch || { patch_status=$?; rm -f php5640-81211.patch; exit "$patch_status"; }
        patch -p1 < php5640-81211.patch || { patch_status=$?; rm -f php5640-81211.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81026 https://bugs.php.net/bug.php?id=81026
      if [ ! -f php5640-81026.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81026"
        echo "https://bugs.php.net/bug.php?id=81026"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81026.patch php5640-81026.patch || { patch_status=$?; rm -f php5640-81026.patch; exit "$patch_status"; }
        dos2unix php5640-81026.patch || { patch_status=$?; rm -f php5640-81026.patch; exit "$patch_status"; }
        patch -p1 < php5640-81026.patch || { patch_status=$?; rm -f php5640-81026.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #79971 https://bugs.php.net/bug.php?id=79971
      if [ ! -f php5640-79971.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #79971"
        echo "https://bugs.php.net/bug.php?id=79971"
        echo
        cp -a $CUR_DIR/patches/php/php5640-79971.patch php5640-79971.patch || { patch_status=$?; rm -f php5640-79971.patch; exit "$patch_status"; }
        dos2unix php5640-79971.patch || { patch_status=$?; rm -f php5640-79971.patch; exit "$patch_status"; }
        patch -p1 < php5640-79971.patch || { patch_status=$?; rm -f php5640-79971.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81719 https://bugs.php.net/bug.php?id=81719
      if [ ! -f php5640-81719.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81719"
        echo "https://bugs.php.net/bug.php?id=81719"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81719.patch php5640-81719.patch || { patch_status=$?; rm -f php5640-81719.patch; exit "$patch_status"; }
        dos2unix php5640-81719.patch || { patch_status=$?; rm -f php5640-81719.patch; exit "$patch_status"; }
        patch -p1 < php5640-81719.patch || { patch_status=$?; rm -f php5640-81719.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81720 https://bugs.php.net/bug.php?id=81720
      if [ ! -f php5640-81720.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81720"
        echo "https://bugs.php.net/bug.php?id=81720"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81720.patch php5640-81720.patch || { patch_status=$?; rm -f php5640-81720.patch; exit "$patch_status"; }
        dos2unix php5640-81720.patch || { patch_status=$?; rm -f php5640-81720.patch; exit "$patch_status"; }
        patch -p1 < php5640-81720.patch || { patch_status=$?; rm -f php5640-81720.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81726 https://bugs.php.net/bug.php?id=81726
      if [ ! -f php5640-81726.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81726"
        echo "https://bugs.php.net/bug.php?id=81726"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81726.patch php5640-81726.patch || { patch_status=$?; rm -f php5640-81726.patch; exit "$patch_status"; }
        dos2unix php5640-81726.patch || { patch_status=$?; rm -f php5640-81726.patch; exit "$patch_status"; }
        patch -p1 < php5640-81726.patch || { patch_status=$?; rm -f php5640-81726.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81727 https://bugs.php.net/bug.php?id=81727
      if [ ! -f php5640-81727.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81727"
        echo "https://bugs.php.net/bug.php?id=81727"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81727.patch php5640-81727.patch || { patch_status=$?; rm -f php5640-81727.patch; exit "$patch_status"; }
        dos2unix php5640-81727.patch || { patch_status=$?; rm -f php5640-81727.patch; exit "$patch_status"; }
        patch -p1 < php5640-81727.patch || { patch_status=$?; rm -f php5640-81727.patch; exit "$patch_status"; }
      fi
      # PHP 5.6 bug #81740 https://bugs.php.net/bug.php?id=81740
      if [ ! -f php5640-81740.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81740"
        echo "https://bugs.php.net/bug.php?id=81740"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81740.patch php5640-81740.patch || { patch_status=$?; rm -f php5640-81740.patch; exit "$patch_status"; }
        dos2unix php5640-81740.patch || { patch_status=$?; rm -f php5640-81740.patch; exit "$patch_status"; }
        patch -p1 < php5640-81740.patch || { patch_status=$?; rm -f php5640-81740.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-81744.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81744"
        echo "https://bugs.php.net/bug.php?id=81744"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81744.patch php5640-81744.patch || { patch_status=$?; rm -f php5640-81744.patch; exit "$patch_status"; }
        dos2unix php5640-81744.patch || { patch_status=$?; rm -f php5640-81744.patch; exit "$patch_status"; }
        patch -p1 < php5640-81744.patch || { patch_status=$?; rm -f php5640-81744.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-81746.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #81746"
        echo "https://bugs.php.net/bug.php?id=81746"
        echo
        cp -a $CUR_DIR/patches/php/php5640-81746.patch php5640-81746.patch || { patch_status=$?; rm -f php5640-81746.patch; exit "$patch_status"; }
        dos2unix php5640-81746.patch || { patch_status=$?; rm -f php5640-81746.patch; exit "$patch_status"; }
        patch -p1 < php5640-81746.patch || { patch_status=$?; rm -f php5640-81746.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2023-0662.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2023-0662"
        echo "https://bugs.php.net/bug.php?id=cve-2023-0662"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2023-0662.patch php5640-cve-2023-0662.patch || { patch_status=$?; rm -f php5640-cve-2023-0662.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2023-0662.patch || { patch_status=$?; rm -f php5640-cve-2023-0662.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2023-0662.patch || { patch_status=$?; rm -f php5640-cve-2023-0662.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-ghsa-76gg-c692-v2mw.patch ]; then
        echo
        echo "patching PHP 5.6 ghsa-76gg-c692-v2mw"
        echo
        cp -a $CUR_DIR/patches/php/php5640-ghsa-76gg-c692-v2mw.patch php5640-ghsa-76gg-c692-v2mw.patch || { patch_status=$?; rm -f php5640-ghsa-76gg-c692-v2mw.patch; exit "$patch_status"; }
        dos2unix php5640-ghsa-76gg-c692-v2mw.patch || { patch_status=$?; rm -f php5640-ghsa-76gg-c692-v2mw.patch; exit "$patch_status"; }
        patch -p1 < php5640-ghsa-76gg-c692-v2mw.patch || { patch_status=$?; rm -f php5640-ghsa-76gg-c692-v2mw.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2023-3823.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2023-3823"
        echo "https://bugs.php.net/bug.php?id=cve-2023-3823"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2023-3823.patch php5640-cve-2023-3823.patch || { patch_status=$?; rm -f php5640-cve-2023-3823.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2023-3823.patch || { patch_status=$?; rm -f php5640-cve-2023-3823.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2023-3823.patch || { patch_status=$?; rm -f php5640-cve-2023-3823.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2023-3824.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2023-3824"
        echo "https://bugs.php.net/bug.php?id=cve-2023-3824"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2023-3824.patch php5640-cve-2023-3824.patch || { patch_status=$?; rm -f php5640-cve-2023-3824.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2023-3824.patch || { patch_status=$?; rm -f php5640-cve-2023-3824.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2023-3824.patch || { patch_status=$?; rm -f php5640-cve-2023-3824.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2024-2756.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2024-2756"
        echo "https://bugs.php.net/bug.php?id=cve-2024-2756"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2024-2756.patch php5640-cve-2024-2756.patch || { patch_status=$?; rm -f php5640-cve-2024-2756.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2024-2756.patch || { patch_status=$?; rm -f php5640-cve-2024-2756.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2024-2756.patch || { patch_status=$?; rm -f php5640-cve-2024-2756.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2024-3096.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2024-3096"
        echo "https://bugs.php.net/bug.php?id=cve-2024-3096"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2024-3096.patch php5640-cve-2024-3096.patch || { patch_status=$?; rm -f php5640-cve-2024-3096.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2024-3096.patch || { patch_status=$?; rm -f php5640-cve-2024-3096.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2024-3096.patch || { patch_status=$?; rm -f php5640-cve-2024-3096.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2024-5458.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2024-5458"
        echo "https://bugs.php.net/bug.php?id=cve-2024-5458"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2024-5458.patch php5640-cve-2024-5458.patch || { patch_status=$?; rm -f php5640-cve-2024-5458.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2024-5458.patch || { patch_status=$?; rm -f php5640-cve-2024-5458.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2024-5458.patch || { patch_status=$?; rm -f php5640-cve-2024-5458.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2024-8925.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2024-8925"
        echo "https://bugs.php.net/bug.php?id=cve-2024-8925"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2024-8925.patch php5640-cve-2024-8925.patch || { patch_status=$?; rm -f php5640-cve-2024-8925.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2024-8925.patch || { patch_status=$?; rm -f php5640-cve-2024-8925.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2024-8925.patch || { patch_status=$?; rm -f php5640-cve-2024-8925.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2024-8926.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2024-8926"
        echo "https://bugs.php.net/bug.php?id=cve-2024-8926"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2024-8926.patch php5640-cve-2024-8926.patch || { patch_status=$?; rm -f php5640-cve-2024-8926.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2024-8926.patch || { patch_status=$?; rm -f php5640-cve-2024-8926.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2024-8926.patch || { patch_status=$?; rm -f php5640-cve-2024-8926.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2024-8927.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2024-8927"
        echo "https://bugs.php.net/bug.php?id=cve-2024-8927"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2024-8927.patch php5640-cve-2024-8927.patch || { patch_status=$?; rm -f php5640-cve-2024-8927.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2024-8927.patch || { patch_status=$?; rm -f php5640-cve-2024-8927.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2024-8927.patch || { patch_status=$?; rm -f php5640-cve-2024-8927.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2026-6735.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2026-6735"
        echo "https://github.com/php/php-src/security/advisories/GHSA-7qg2-v9fj-4mwv"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2026-6735.patch php5640-cve-2026-6735.patch || { patch_status=$?; rm -f php5640-cve-2026-6735.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2026-6735.patch || { patch_status=$?; rm -f php5640-cve-2026-6735.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2026-6735.patch || { patch_status=$?; rm -f php5640-cve-2026-6735.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-from-8.2.36-to-5.6.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #from-8.2.36-to-5.6"
        echo "https://www.php.net/ChangeLog-8.php#8.2.36"
        echo
        cp -a $CUR_DIR/patches/php/php5640-from-8.2.36-to-5.6.patch php5640-from-8.2.36-to-5.6.patch || { patch_status=$?; rm -f php5640-from-8.2.36-to-5.6.patch; exit "$patch_status"; }
        dos2unix php5640-from-8.2.36-to-5.6.patch || { patch_status=$?; rm -f php5640-from-8.2.36-to-5.6.patch; exit "$patch_status"; }
        patch -p1 < php5640-from-8.2.36-to-5.6.patch || { patch_status=$?; rm -f php5640-from-8.2.36-to-5.6.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2026-129292-free.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2026-129292-free"
        echo "https://github.com/php/php-src/security/advisories/GHSA-3mg3-cr28-46gc"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2026-129292-free.patch php5640-cve-2026-129292-free.patch || { patch_status=$?; rm -f php5640-cve-2026-129292-free.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2026-129292-free.patch || { patch_status=$?; rm -f php5640-cve-2026-129292-free.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2026-129292-free.patch || { patch_status=$?; rm -f php5640-cve-2026-129292-free.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-sury-110-111.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #sury-110-111"
        echo "https://github.com/php/php-src/issues/25628"
        echo
        cp -a $CUR_DIR/patches/php/php5640-sury-110-111.patch php5640-sury-110-111.patch || { patch_status=$?; rm -f php5640-sury-110-111.patch; exit "$patch_status"; }
        dos2unix php5640-sury-110-111.patch || { patch_status=$?; rm -f php5640-sury-110-111.patch; exit "$patch_status"; }
        patch -p1 < php5640-sury-110-111.patch || { patch_status=$?; rm -f php5640-sury-110-111.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-own-8.2.37-to-5.6.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #own-8.2.37-to-5.6"
        echo "https://www.php.net/ChangeLog-8.php#8.2.37"
        echo
        cp -a $CUR_DIR/patches/php/php5640-own-8.2.37-to-5.6.patch php5640-own-8.2.37-to-5.6.patch || { patch_status=$?; rm -f php5640-own-8.2.37-to-5.6.patch; exit "$patch_status"; }
        dos2unix php5640-own-8.2.37-to-5.6.patch || { patch_status=$?; rm -f php5640-own-8.2.37-to-5.6.patch; exit "$patch_status"; }
        patch -p1 < php5640-own-8.2.37-to-5.6.patch || { patch_status=$?; rm -f php5640-own-8.2.37-to-5.6.patch; exit "$patch_status"; }
      fi
      if [ ! -f php5640-cve-2026-109618.patch ]; then
        echo
        echo "patching PHP 5.6 for bug #cve-2026-109618"
        echo "https://github.com/php/php-src/security/advisories/GHSA-w8hw-w9fx-j79w"
        echo
        cp -a $CUR_DIR/patches/php/php5640-cve-2026-109618.patch php5640-cve-2026-109618.patch || { patch_status=$?; rm -f php5640-cve-2026-109618.patch; exit "$patch_status"; }
        dos2unix php5640-cve-2026-109618.patch || { patch_status=$?; rm -f php5640-cve-2026-109618.patch; exit "$patch_status"; }
        patch -p1 < php5640-cve-2026-109618.patch || { patch_status=$?; rm -f php5640-cve-2026-109618.patch; exit "$patch_status"; }
      fi
    fi

    if [[ "$PHPVER_ID" = '70213' || "$PHPVER_ID" = '70125' ]]; then
      # patch PHP 7.2.13 and 7.1.25 missing CVE patch
      # https://bugs.php.net/bug.php?id=77020
      if [ ! -f ext/imap/77020fix.patch ]; then
        echo
        echo "patching PHP for CVE-2018-19935"
        echo "https://bugs.php.net/bug.php?id=77020"
        echo
        pushd ext/imap
        cp -a $CUR_DIR/patches/php/77020fix.patch 77020fix.patch || { patch_status=$?; rm -f 77020fix.patch; exit "$patch_status"; }
        dos2unix 77020fix.patch || { patch_status=$?; rm -f 77020fix.patch; exit "$patch_status"; }
        patch --ignore-whitespace < 77020fix.patch || { patch_status=$?; rm -f 77020fix.patch; exit "$patch_status"; }
        popd
      fi
    fi
    if [[ "$PHPVER_ID" = '70300' ]]; then
      # patch PHP 7.3.0 missing CVE patch
      # https://bugs.php.net/bug.php?id=77275
      if [ ! -f 77275fix.patch ]; then
        echo
        echo "patching PHP Zend Opcache Bug"
        echo "https://bugs.php.net/bug.php?id=77275"
        echo
        cp -a $CUR_DIR/patches/php/77275fix.patch 77275fix.patch || { patch_status=$?; rm -f 77275fix.patch; exit "$patch_status"; }
        dos2unix 77275fix.patch || { patch_status=$?; rm -f 77275fix.patch; exit "$patch_status"; }
        patch --ignore-whitespace -p1 < 77275fix.patch || { patch_status=$?; rm -f 77275fix.patch; exit "$patch_status"; }
      fi
    fi
    if [[ "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.0' ]] && [[ "$PHPVER_ID" -ge '70000' && "$PHPVER_ID" -le '70033' ]]; then
      # backport security bug patch from PHP 7.1. to 7.0.33
      phpseven_bugids='77369 77370 77371 77381 77418 77247 77242 77380 77540 77563 77396 77431 77630 76846 php-openssl-cert 77753 77831 sqlite3-defensive 77950 77967 77988 78069 77919 78222 78256 75457 78380 78599 78862 78863 78793 78878 78910 79037 79099 77569 79221 79082 php-openssl-cert2 79282 79329 79330 79465 78875 78876 79797 79877 79699 mysqlnd-fix 77423 80672 80710 81122 76488 81211 81026 79971 81719 81720 81726 81727 81740 81744 81746 cve-2023-0662 ghsa-76gg-c692-v2mw cve-2023-3823 cve-2023-3824 cve-2024-2756 cve-2024-3096 cve-2024-5458 cve-2024-8925 cve-2024-8926 cve-2024-8927'
      for bugid in $phpseven_bugids; do
        if [[ ! -f "php7033-${bugid}.patch" && -f "$CUR_DIR/patches/php/php7033-${bugid}.patch" ]]; then
          echo
          if [[ "$bugid" = 'sqlite3-defensive' ]]; then
            echo "patching PHP 7.0.33+ sqlite3-defensive patch"
          elif [[ "$bugid" = 'php-openssl-cert' ]]; then
            echo "patching PHP 7.0.33+ php-openssl-cert patch"
          elif [[ "$bugid" = 'php-openssl-cert2' ]]; then
            echo "patching PHP 7.0.33+ php-openssl-cert patch #2"
          elif [[ "$bugid" = 'mysqlnd-fix' ]]; then
            if [[ "$PHP_MYSQLND_PATCH_FIX" = [yY] ]]; then
              echo "patching PHP 7.0.33 backport mysqlnd fix from PHP 7.3 for MariaDB issue https://jira.mariadb.org/browse/MDEV-24121"
              echo
              cp -a $CUR_DIR/patches/php/php7033-${bugid}.patch php7033-${bugid}.patch || { patch_status=$?; rm -f php7033-${bugid}.patch; exit "$patch_status"; }
              dos2unix php7033-${bugid}.patch || { patch_status=$?; rm -f php7033-${bugid}.patch; exit "$patch_status"; }
              patch -p1 < php7033-${bugid}.patch || { patch_status=$?; rm -f php7033-${bugid}.patch; exit "$patch_status"; }
            else
              echo "skipping PHP 7.0.33 mysqlnd fix (PHP_MYSQLND_PATCH_FIX='$PHP_MYSQLND_PATCH_FIX')"
            fi
          else
            echo "Patching PHP 7.0.33+ for bug #${bugid}"
            echo "https://bugs.php.net/bug.php?id=${bugid}"
          fi
          if [[ "$bugid" != 'mysqlnd-fix' ]]; then
            echo
            # Copy the patch file
            cp -a $CUR_DIR/patches/php/php7033-${bugid}.patch php7033-${bugid}.patch || { patch_status=$?; rm -f php7033-${bugid}.patch; exit "$patch_status"; }
            dos2unix php7033-${bugid}.patch || { patch_status=$?; rm -f php7033-${bugid}.patch; exit "$patch_status"; }
            # Attempt to apply the patch
            patch_out=$(patch -p1 < php7033-${bugid}.patch 2>&1)
            patch_rc=$?
            printf '%s\n' "$patch_out"
            if [[ "$patch_rc" -eq 0 ]]; then
              echo "Patch applied successfully for bug #${bugid}"
            elif php_patch_news_only_reject "php7033-${bugid}.patch" "$patch_rc" "$patch_out"; then
              echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
              [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
              rm -f NEWS.rej
            else
              echo "Patching failed for bug #${bugid}"
              # Check each target file for .orig and .rej files
              # Create a temporary file
              temp_file=$(mktemp)

              # Use grep to find the necessary information and store it in the temporary file
              grep -oP '(?<=\+\+\+ )[^\s]+' "php7033-${bugid}.patch" > "$temp_file"

              # Read from the temporary file
              while read -r file; do
                # Remove the 'b/' prefix from the filename
                file=$(echo "$file" | sed 's/b\///')
                # Check if the original and reject files exist
                if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                  echo "Restoring original file: $file"
                  mv -f "$file.orig" "$file"
                  rm "$file.rej"
                fi
              done < "$temp_file"

              # Remove the temporary file
              rm "$temp_file"
              rm -f php7033-${bugid}.patch
              exit 1
            fi
          fi
        elif [[ ! -f "php7033-${bugid}.patch" ]]; then
          echo
          echo "Patching failed for bug #${bugid}"
          echo "Patch file not found: $CUR_DIR/patches/php/php7033-${bugid}.patch"
          exit 1
        else
          echo "php7033-${bugid}.patch patch file already applied"
        fi
      done
    fi
    if [[ "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.1' ]] && [[ "$PHPVER_ID" -ge '70100' && "$PHPVER_ID" -le '70133' ]]; then
      # backport security bug patch from PHP 7.3. to 7.1.33
      phpseven_bugids='78862 78863 78793 78878 78910 79037 79091 79099 77569 79221 79082 php-openssl-cert 79282 79329 79330 79465 78875 78876 79797 79877 79699 79601 mysqlnd-fix 77423 80672 80710 81122 76452 81211 81026 79971 81719 81720 81726 81727 81740 81744 81746 cve-2023-0662 ghsa-76gg-c692-v2mw cve-2023-3823 cve-2023-3824 cve-2024-2756 cve-2024-3096 cve-2024-5458 cve-2024-8925 cve-2024-8926 cve-2024-8927'
      for bugid in $phpseven_bugids; do
        if [[ ! -f "php7133-${bugid}.patch" && -f "$CUR_DIR/patches/php/php7133-${bugid}.patch" ]]; then
          echo
          if [[ "$bugid" = 'sqlite3-defensive' ]]; then
            echo "patching PHP 7.1.33+ sqlite3-defensive patch"
          elif [[ "$bugid" = 'php-openssl-cert' ]]; then
            echo "patching PHP 7.1.33+ php-openssl-cert patch"
          elif [[ "$bugid" = 'mysqlnd-fix' ]]; then
            if [[ "$PHP_MYSQLND_PATCH_FIX" = [yY] ]]; then
              echo "patching PHP 7.1.33 backport mysqlnd fix from PHP 7.3 for MariaDB issue https://jira.mariadb.org/browse/MDEV-24121"
              echo
              cp -a $CUR_DIR/patches/php/php7133-${bugid}.patch php7133-${bugid}.patch || { patch_status=$?; rm -f php7133-${bugid}.patch; exit "$patch_status"; }
              dos2unix php7133-${bugid}.patch || { patch_status=$?; rm -f php7133-${bugid}.patch; exit "$patch_status"; }
              patch -p1 < php7133-${bugid}.patch || { patch_status=$?; rm -f php7133-${bugid}.patch; exit "$patch_status"; }
            else
              echo "skipping PHP 7.1.33 mysqlnd fix (PHP_MYSQLND_PATCH_FIX='$PHP_MYSQLND_PATCH_FIX')"
            fi
          else
            echo "Patching PHP 7.1.33+ for bug #${bugid}"
            echo "https://bugs.php.net/bug.php?id=${bugid}"
          fi
          if [[ "$bugid" != 'mysqlnd-fix' ]]; then
            echo
            # Copy the patch file
            cp -a $CUR_DIR/patches/php/php7133-${bugid}.patch php7133-${bugid}.patch || { patch_status=$?; rm -f php7133-${bugid}.patch; exit "$patch_status"; }
            dos2unix php7133-${bugid}.patch || { patch_status=$?; rm -f php7133-${bugid}.patch; exit "$patch_status"; }
            # Attempt to apply the patch
            patch_out=$(patch -p1 < php7133-${bugid}.patch 2>&1)
            patch_rc=$?
            printf '%s\n' "$patch_out"
            if [[ "$patch_rc" -eq 0 ]]; then
              echo "Patch applied successfully for bug #${bugid}"
            elif php_patch_news_only_reject "php7133-${bugid}.patch" "$patch_rc" "$patch_out"; then
              echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
              [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
              rm -f NEWS.rej
            else
              echo "Patching failed for bug #${bugid}"
              # Check each target file for .orig and .rej files
              # Create a temporary file
              temp_file=$(mktemp)

              # Use grep to find the necessary information and store it in the temporary file
              grep -oP '(?<=\+\+\+ )[^\s]+' "php7133-${bugid}.patch" > "$temp_file"

              # Read from the temporary file
              while read -r file; do
                # Remove the 'b/' prefix from the filename
                file=$(echo "$file" | sed 's/b\///')
                # Check if the original and reject files exist
                if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                  echo "Restoring original file: $file"
                  mv -f "$file.orig" "$file"
                  rm "$file.rej"
                fi
              done < "$temp_file"

              # Remove the temporary file
              rm "$temp_file"
              rm -f php7133-${bugid}.patch
              exit 1
            fi
          fi
        elif [[ ! -f "php7133-${bugid}.patch" ]]; then
          echo
          echo "Patching failed for bug #${bugid}"
          echo "Patch file not found: $CUR_DIR/patches/php/php7133-${bugid}.patch"
          exit 1
        else
          echo "php7133-${bugid}.patch patch file already applied"
        fi
      done
    fi
    if [[ "$PHPVER_ID" -ge '70200' && "$PHPVER_ID" -lt '70300' ]]; then
      phpseven_bugids='mysqlnd-fix'
      for bugid in $phpseven_bugids; do
        if [[ ! -f "php72-${bugid}.patch" && -f "$CUR_DIR/patches/php/php72-${bugid}.patch" ]]; then
          echo
          if [[ "$bugid" = 'mysqlnd-fix' && "$PHP_MYSQLND_PATCH_FIX" = [yY] ]]; then
            echo "patching PHP 7.2.x branch backport mysqlnd fix from PHP 7.3 for MariaDB issue https://jira.mariadb.org/browse/MDEV-24121"
            echo
            cp -a $CUR_DIR/patches/php/php72-${bugid}.patch php72-${bugid}.patch || { patch_status=$?; rm -f php72-${bugid}.patch; exit "$patch_status"; }
            dos2unix php72-${bugid}.patch || { patch_status=$?; rm -f php72-${bugid}.patch; exit "$patch_status"; }
            patch -p1 < php72-${bugid}.patch || { patch_status=$?; rm -f php72-${bugid}.patch; exit "$patch_status"; }
          fi
          if [[ "$bugid" != 'mysqlnd-fix' ]]; then
            echo
            cp -a $CUR_DIR/patches/php/php72-${bugid}.patch php72-${bugid}.patch || { patch_status=$?; rm -f php72-${bugid}.patch; exit "$patch_status"; }
            dos2unix php72-${bugid}.patch || { patch_status=$?; rm -f php72-${bugid}.patch; exit "$patch_status"; }
            patch -p1 < php72-${bugid}.patch || { patch_status=$?; rm -f php72-${bugid}.patch; exit "$patch_status"; }
          fi
        fi
      done
    fi
    if [[ "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.2' ]] && [[ "$PHPVER_ID" -ge '70200' && "$PHPVER_ID" -le '70234' ]]; then
      # backport security bug patch from PHP 7.3. to 7.2.34
      phpseven_bugids='77423 80672 80710 81122 76452 81211 81026 79971 81719 81720 81726 81727 81738 81740 81744 81746 cve-2023-0662 ghsa-76gg-c692-v2mw cve-2023-3823 cve-2023-3824 cve-2024-2756 cve-2024-3096 cve-2024-5458 cve-2024-8925 cve-2024-8926 cve-2024-8927 cve-2024-11236 cve-2024-11234 cve-2024-8932 cve-2024-11233 ghsa-4w77-75f9-2c8w cve-2025-14178 cve-2026-6722 cve-2026-7261 cve-2026-7262 cve-2026-6735 cve-2026-7568 cve-2026-14355 cve-2026-9672 cve-2026-17543 cve-2026-7260 from-8.2.34-to-7.2 cve-2026-109618 from-8.2.36-to-7.2 from-8.2.37-to-7.2'
      for bugid in $phpseven_bugids; do
        if [[ ! -f "php7234-${bugid}.patch" && -f "$CUR_DIR/patches/php/php7234-${bugid}.patch" ]]; then
          echo
          if [[ "$bugid" != 'php-openssl-cert' ]]; then
            echo "Patching PHP 7.2.34+ for bug #${bugid}"
            echo "https://bugs.php.net/bug.php?id=${bugid}"
          elif [[ "$bugid" = 'sqlite3-defensive' ]]; then
            echo "patching PHP 7.2.34+ sqlite3-defensive patch"
          elif [[ "$bugid" = 'php-openssl-cert' ]]; then
            echo "patching PHP 7.2.34+ php-openssl-cert patch"
          elif [[ "$bugid" = 'mysqlnd-fix' && "$PHP_MYSQLND_PATCH_FIX" = [yY] ]]; then
            echo "patching PHP 7.2.34 backport mysqlnd fix from PHP 7.3 for MariaDB issue https://jira.mariadb.org/browse/MDEV-24121"
            echo
            cp -a $CUR_DIR/patches/php/php7234-${bugid}.patch php7234-${bugid}.patch || { patch_status=$?; rm -f php7234-${bugid}.patch; exit "$patch_status"; }
            dos2unix php7234-${bugid}.patch || { patch_status=$?; rm -f php7234-${bugid}.patch; exit "$patch_status"; }
            patch -p1 < php7234-${bugid}.patch || { patch_status=$?; rm -f php7234-${bugid}.patch; exit "$patch_status"; }
          fi
          if [[ "$bugid" != 'mysqlnd-fix' ]]; then
            echo
            # Copy the patch file
            cp -a $CUR_DIR/patches/php/php7234-${bugid}.patch php7234-${bugid}.patch || { patch_status=$?; rm -f php7234-${bugid}.patch; exit "$patch_status"; }
            dos2unix php7234-${bugid}.patch || { patch_status=$?; rm -f php7234-${bugid}.patch; exit "$patch_status"; }
            # Attempt to apply the patch
            patch_out=$(patch -p1 < php7234-${bugid}.patch 2>&1)
            patch_rc=$?
            printf '%s\n' "$patch_out"
            if [[ "$patch_rc" -eq 0 ]]; then
              echo "Patch applied successfully for bug #${bugid}"
            elif php_patch_news_only_reject "php7234-${bugid}.patch" "$patch_rc" "$patch_out"; then
              echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
              [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
              rm -f NEWS.rej
            else
              echo "Patching failed for bug #${bugid}"
              # Check each target file for .orig and .rej files
              # Create a temporary file
              temp_file=$(mktemp)

              # Use grep to find the necessary information and store it in the temporary file
              grep -oP '(?<=\+\+\+ )[^\s]+' "php7234-${bugid}.patch" > "$temp_file"

              # Read from the temporary file
              while read -r file; do
                # Remove the 'b/' prefix from the filename
                file=$(echo "$file" | sed 's/b\///')
                # Check if the original and reject files exist
                if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                  echo "Restoring original file: $file"
                  mv -f "$file.orig" "$file"
                  rm "$file.rej"
                fi
              done < "$temp_file"

              # Remove the temporary file
              rm "$temp_file"
              rm -f php7234-${bugid}.patch
              exit 1
            fi
          fi
        elif [[ ! -f "php7234-${bugid}.patch" ]]; then
          echo
          echo "Patching failed for bug #${bugid}"
          echo "Patch file not found: $CUR_DIR/patches/php/php7234-${bugid}.patch"
          exit 1
        else
          echo "php7234-${bugid}.patch patch file already applied"
        fi
      done
    fi
    if [[ "$PHPVER_ID" -ge '70304' && "$PHPVER_ID" -le '70306' ]]; then
      # backport security bug patch for php 7.3
      # fix lands in PHP 7.3.7 so backport for 7.3.4 to 7.3.6 https://bugs.php.net/bug.php?id=77955
      phpseven_bugids='77955'
      for bugid in $phpseven_bugids; do
        if [[ ! -f "php735-${bugid}.patch" && -f "$CUR_DIR/patches/php/php735-${bugid}.patch" ]]; then
          echo
          if [[ "$bugid" != 'php-openssl-cert' ]]; then
            echo "patching PHP 7.3.4+ for bug #${bugid}"
            echo "https://bugs.php.net/bug.php?id=${bugid}"
          fi
          echo
          cp -a $CUR_DIR/patches/php/php735-${bugid}.patch php735-${bugid}.patch || { patch_status=$?; rm -f php735-${bugid}.patch; exit "$patch_status"; }
          dos2unix php735-${bugid}.patch || { patch_status=$?; rm -f php735-${bugid}.patch; exit "$patch_status"; }
          patch -p1 < php735-${bugid}.patch || { patch_status=$?; rm -f php735-${bugid}.patch; exit "$patch_status"; }
        fi
      done
    fi
    if [[ "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.3' ]] && [[ "$PHPVER_ID" -ge '70300' && "$PHPVER_ID" -le '70333' ]]; then
      # backport security bug patch for php 7.3
      phpseven_bugids='81026 81719 81720 pcre1038 81726 81727 81738 81740 81744 81746 cve-2023-0662 ghsa-76gg-c692-v2mw cve-2023-3823 cve-2023-3824 cve-2024-2756 cve-2024-3096 cve-2024-5458 cve-2024-8925 cve-2024-8926 cve-2024-8927 cve-2024-11236 cve-2024-11234 cve-2024-8932 cve-2024-11233 ghsa-4w77-75f9-2c8w cve-2024-8929 cve-2025-14178 cve-2026-6722 cve-2026-7261 cve-2026-7262 cve-2026-6735 cve-2026-7568 cve-2026-14355 cve-2026-9672 cve-2026-17543 cve-2026-7260 from-8.2.34-to-7.3 cve-2026-109618 from-8.2.36-to-7.3 from-8.2.37-to-7.3'
      for bugid in $phpseven_bugids; do
        # bug #81026 fix is already in PHP 7.3.32+ tarballs
        if [[ "$bugid" = '81026' && "$PHPVER_ID" -ge '70332' ]]; then
          echo "php7331-${bugid}.patch skipped: fix included in PHP 7.3.32+"
          continue
        fi
        if [[ ! -f "php7331-${bugid}.patch" && -f "$CUR_DIR/patches/php/php7331-${bugid}.patch" ]]; then
          echo
          # php7331-pcre1038
          if [[ "$bugid" = 'pcre1038' ]]; then
            cp -a $CUR_DIR/patches/php/php7331-${bugid}.patch php7331-${bugid}.patch || { patch_status=$?; rm -f php7331-${bugid}.patch; exit "$patch_status"; }
            dos2unix php7331-${bugid}.patch || { patch_status=$?; rm -f php7331-${bugid}.patch; exit "$patch_status"; }
            patch -p1 < php7331-${bugid}.patch || { patch_status=$?; rm -f php7331-${bugid}.patch; exit "$patch_status"; }
            continue
          elif [[ "$bugid" != 'php-openssl-cert' ]]; then
            echo "Patching PHP 7.3.31 for bug #${bugid}"
            echo "https://bugs.php.net/bug.php?id=${bugid}"
          fi
          echo
          # Copy the patch file
          cp -a $CUR_DIR/patches/php/php7331-${bugid}.patch php7331-${bugid}.patch || { patch_status=$?; rm -f php7331-${bugid}.patch; exit "$patch_status"; }
          dos2unix php7331-${bugid}.patch || { patch_status=$?; rm -f php7331-${bugid}.patch; exit "$patch_status"; }
          # Attempt to apply the patch
          patch_out=$(patch -p1 < php7331-${bugid}.patch 2>&1)
          patch_rc=$?
          printf '%s\n' "$patch_out"
          if [[ "$patch_rc" -eq 0 ]]; then
            echo "Patch applied successfully for bug #${bugid}"
          elif php_patch_news_only_reject "php7331-${bugid}.patch" "$patch_rc" "$patch_out"; then
            echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
            [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
            rm -f NEWS.rej
          else
            echo "Patching failed for bug #${bugid}"
            # Check each target file for .orig and .rej files
            # Create a temporary file
            temp_file=$(mktemp)

            # Use grep to find the necessary information and store it in the temporary file
            grep -oP '(?<=\+\+\+ )[^\s]+' "php7331-${bugid}.patch" > "$temp_file"

            # Read from the temporary file
            while read -r file; do
              # Remove the 'b/' prefix from the filename
              file=$(echo "$file" | sed 's/b\///')
              # Check if the original and reject files exist
              if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                echo "Restoring original file: $file"
                mv -f "$file.orig" "$file"
                rm "$file.rej"
              fi
            done < "$temp_file"

            # Remove the temporary file
            rm "$temp_file"
            rm -f php7331-${bugid}.patch
            exit 1
          fi
        elif [[ ! -f "php7331-${bugid}.patch" ]]; then
          echo
          echo "Patching failed for bug #${bugid}"
          echo "Patch file not found: $CUR_DIR/patches/php/php7331-${bugid}.patch"
          exit 1
        else
          echo "php7331-${bugid}.patch patch file already applied"
        fi
      done
    fi
  fi
  if [[ "$FPM_WAKEUP_PATCH" = [yY] && -f "$CUR_DIR/patches/php/intel/reduce-fpm-event-wakeups.patch" ]]; then
    echo
    echo "PHP-FPM patch to reduce event wakeups"
    echo
    cp -a "$CUR_DIR/patches/php/intel/reduce-fpm-event-wakeups.patch" reduce-fpm-event-wakeups.patch || { patch_status=$?; rm -f reduce-fpm-event-wakeups.patch; exit "$patch_status"; }
    dos2unix reduce-fpm-event-wakeups.patch || { patch_status=$?; rm -f reduce-fpm-event-wakeups.patch; exit "$patch_status"; }
    patch -p1 < reduce-fpm-event-wakeups.patch || { patch_status=$?; rm -f reduce-fpm-event-wakeups.patch; exit "$patch_status"; }
  fi
  if [[ "$PHP_PATCH" = [yY] && "$PHPVER_ID" -eq '70402' ]]; then
    # echo
    # echo "revert PHP 7.4.2 main/php_variables.c to PHP 7.4.1 version"
    # echo "https://community.centminmod.com/posts/81184/"
    # wget -4 https://raw.githubusercontent.com/php/php-src/PHP-7.4.1/main/php_variables.c -O main/php_variables.c

    # backport security bug patch for php 7.4
    # 79174 https://community.centminmod.com/posts/81231/
    phpseven_bugids='79174'
    for bugid in $phpseven_bugids; do
      if [[ ! -f "php742-${bugid}.patch" && -f "$CUR_DIR/patches/php/php742-${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 7.4.2 for bug #${bugid}"
          echo "https://bugs.php.net/bug.php?id=${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/php742-${bugid}.patch php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
        dos2unix php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
        patch -p1 < php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$PHP_PATCH" = [yY] && "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -le '70432' ]]; then
    # for 7.4.0 to 7.4.32 only
    phpseven_bugids='81738 81739'
    for bugid in $phpseven_bugids; do
      if [[ ! -f "php742-${bugid}.patch" && -f "$CUR_DIR/patches/php/php742-${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 7.4.2 for bug #${bugid}"
          echo "https://bugs.php.net/bug.php?id=${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/php742-${bugid}.patch php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
        dos2unix php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
        patch -p1 < php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$PHP_PATCH" = [yY] && "$PHPVER_ID" -ge '70433' && "$PHPVER_ID" -le '70434' ]]; then
      # for 7.4.33 to 7.4.34 only
      phpseven_bugids='81740 81744 81746 cve-2023-0662 ghsa-76gg-c692-v2mw cve-2023-3823 cve-2023-3824 cve-2024-2756 cve-2024-3096 cve-2024-5458 cve-2024-8925 cve-2024-8926 cve-2024-8927 cve-2024-9026 cve-2024-11236 cve-2024-11234 cve-2024-8932 cve-2024-11233 ghsa-4w77-75f9-2c8w cve-2024-8929 cve-2025-1217 cve-2025-1734 cve-2025-1861 cve-2025-1736 cve-2025-1219 cve-2025-6491 cve-2025-1220 cve-2025-1735 cve-2025-14177 cve-2025-14178 ghsa-www2-q4fc-65wf pcretests cve-2026-6722 cve-2026-7261 cve-2026-7262 cve-2026-6735 cve-2026-7568 cve-2026-7258 cve-2026-14355 cve-2026-9672 cve-2026-17543 cve-2026-7260 gh22643 from-8.2.34-to-7.4 7.4-cve-2026-109618 from-8.2.36-to-7.4 from-8.2.37-to-7.4 7.4-c89-exec-loops'

      for bugid in $phpseven_bugids; do
          if [[ ! -f "php742-${bugid}.patch" && -f "$CUR_DIR/patches/php/php742-${bugid}.patch" ]]; then
              echo
              if [[ "$bugid" != 'php-openssl-cert' ]]; then
                  echo "Patching PHP 7.4.33 for bug #${bugid}"
                  echo "https://bugs.php.net/bug.php?id=${bugid}"
              fi
              echo

              # Copy the patch file
              cp -a $CUR_DIR/patches/php/php742-${bugid}.patch php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }
              dos2unix php742-${bugid}.patch || { patch_status=$?; rm -f php742-${bugid}.patch; exit "$patch_status"; }

              # Attempt to apply the patch
              patch_out=$(patch -p1 < php742-${bugid}.patch 2>&1)
              patch_rc=$?
              printf '%s\n' "$patch_out"
              if [[ "$patch_rc" -eq 0 ]]; then
                  echo "Patch applied successfully for bug #${bugid}"
              elif php_patch_news_only_reject "php742-${bugid}.patch" "$patch_rc" "$patch_out"; then
                  echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
                  [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
                  rm -f NEWS.rej
              else
                  echo "Patching failed for bug #${bugid}"

                  # Check each target file for .orig and .rej files
                  # Create a temporary file
                  temp_file=$(mktemp)

                  # Use grep to find the necessary information and store it in the temporary file
                  grep -oP '(?<=\+\+\+ )[^\s]+' "php742-${bugid}.patch" > "$temp_file"

                  # Read from the temporary file
                  while read -r file; do
                    # Remove the 'b/' prefix from the filename
                    file=$(echo "$file" | sed 's/b\///')
                    # Check if the original and reject files exist
                    if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                      echo "Restoring original file: $file"
                      mv -f "$file.orig" "$file"
                      rm "$file.rej"
                    fi
                  done < "$temp_file"

                  # Remove the temporary file
                  rm "$temp_file"
                  rm -f php742-${bugid}.patch
                  exit 1
              fi
          elif [[ ! -f "php742-${bugid}.patch" ]]; then
            echo
            echo "Patching failed for bug #${bugid}"
            echo "Patch file not found: $CUR_DIR/patches/php/php742-${bugid}.patch"
            exit 1
          else
            echo "php742-${bugid}.patch patch file already applied"
          fi
      done
  fi
  if [[ "$PHP_PATCH" = [yY] && "$PHPVER_ID" -ge '80000' && "$PHPVER_ID" -le '80099' ]]; then
      # for 8.0.x only
      phpeight_bugids='cve-2024-2756 cve-2024-3096 cve-2024-5458 cve-2024-8925 cve-2024-8926 cve-2024-8927 cve-2024-9026 cve-2024-11236 cve-2024-11234 cve-2024-8932 cve-2024-11233 ghsa-4w77-75f9-2c8w cve-2024-8929 cve-2025-1217 cve-2025-1734 cve-2025-1861 cve-2025-1736 cve-2025-1219 cve-2025-6491 cve-2025-1220 cve-2025-1735 pcretests cve-2025-14177 cve-2025-14178 ghsa-www2-q4fc-65wf cve-2025-14179 cve-2026-6722 cve-2026-7261 cve-2026-7262 cve-2026-6735 cve-2026-7259 cve-2026-7568 cve-2026-7258 cve-2026-14355 cve-2026-9672 cve-2026-17543 cve-2026-7260 gh22643 from-8.2.34-to-8.0 8.0-cve-2026-109618 from-8.2.36-to-8.0 from-8.2.37-to-8.0'

      for bugid in $phpeight_bugids; do
          if [[ ! -f "php80-${bugid}.patch" && -f "$CUR_DIR/patches/php/php80-${bugid}.patch" ]]; then
              echo
              if [[ "$bugid" != 'php-openssl-cert' ]]; then
                  echo "Patching PHP 8.0.x for bug #${bugid}"
                  echo "https://bugs.php.net/bug.php?id=${bugid}"
              fi
              echo

              # Copy the patch file
              cp -a $CUR_DIR/patches/php/php80-${bugid}.patch php80-${bugid}.patch || { patch_status=$?; rm -f php80-${bugid}.patch; exit "$patch_status"; }
              dos2unix php80-${bugid}.patch || { patch_status=$?; rm -f php80-${bugid}.patch; exit "$patch_status"; }

              # Attempt to apply the patch
              patch_out=$(patch -p1 < php80-${bugid}.patch 2>&1)
              patch_rc=$?
              printf '%s\n' "$patch_out"
              if [[ "$patch_rc" -eq 0 ]]; then
                  echo "Patch applied successfully for bug #${bugid}"
              elif php_patch_news_only_reject "php80-${bugid}.patch" "$patch_rc" "$patch_out"; then
                  echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
                  [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
                  rm -f NEWS.rej
              else
                  echo "Patching failed for bug #${bugid}"

                  # Check each target file for .orig and .rej files
                  # Create a temporary file
                  temp_file=$(mktemp)

                  # Use grep to find the necessary information and store it in the temporary file
                  grep -oP '(?<=\+\+\+ )[^\s]+' "php80-${bugid}.patch" > "$temp_file"

                  # Read from the temporary file
                  while read -r file; do
                    # Remove the 'b/' prefix from the filename
                    file=$(echo "$file" | sed 's/b\///')
                    # Check if the original and reject files exist
                    if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                      echo "Restoring original file: $file"
                      mv -f "$file.orig" "$file"
                      rm "$file.rej"
                    fi
                  done < "$temp_file"

                  # Remove the temporary file
                  rm "$temp_file"
                  rm -f php80-${bugid}.patch
                  exit 1
              fi
          elif [[ ! -f "php80-${bugid}.patch" ]]; then
              echo
              echo "Patching failed for bug #${bugid}"
              echo "Patch file not found: $CUR_DIR/patches/php/php80-${bugid}.patch"
              exit 1
          else
              echo "php80-${bugid}.patch patch file already applied"
          fi
      done
  fi
  if [[ "$PHP_PATCH" = [yY] && "$PHPVER_ID" -ge '80100' && "$PHPVER_ID" -le '80199' ]]; then
      # for 8.1.x only
      phpeightone_bugids='cve-2025-14179 cve-2026-6722 cve-2026-7261 cve-2026-7262 cve-2026-6735 cve-2026-7259 cve-2026-7568 cve-2026-7258 cve-2026-14355 cve-2026-9672 cve-2026-17543 cve-2026-7260 gh22643 from-8.2.34-to-8.1 8.1-cve-2026-109618 from-8.2.36-to-8.1 from-8.2.37-to-8.1'

      for bugid in $phpeightone_bugids; do
          if [[ ! -f "php81-${bugid}.patch" && -f "$CUR_DIR/patches/php/php81-${bugid}.patch" ]]; then
              echo
              if [[ "$bugid" != 'php-openssl-cert' ]]; then
                  echo "Patching PHP 8.1.x for bug #${bugid}"
                  echo "https://bugs.php.net/bug.php?id=${bugid}"
              fi
              echo

              # Copy the patch file
              cp -a $CUR_DIR/patches/php/php81-${bugid}.patch php81-${bugid}.patch || { patch_status=$?; rm -f php81-${bugid}.patch; exit "$patch_status"; }
              dos2unix php81-${bugid}.patch || { patch_status=$?; rm -f php81-${bugid}.patch; exit "$patch_status"; }

              # Attempt to apply the patch
              patch_out=$(patch -p1 < php81-${bugid}.patch 2>&1)
              patch_rc=$?
              printf '%s\n' "$patch_out"
              if [[ "$patch_rc" -eq 0 ]]; then
                  echo "Patch applied successfully for bug #${bugid}"
              elif php_patch_news_only_reject "php81-${bugid}.patch" "$patch_rc" "$patch_out"; then
                  echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
                  [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
                  rm -f NEWS.rej
              else
                  echo "Patching failed for bug #${bugid}"

                  # Check each target file for .orig and .rej files
                  # Create a temporary file
                  temp_file=$(mktemp)

                  # Use grep to find the necessary information and store it in the temporary file
                  grep -oP '(?<=\+\+\+ )[^\s]+' "php81-${bugid}.patch" > "$temp_file"

                  # Read from the temporary file
                  while read -r file; do
                    # Remove the 'b/' prefix from the filename
                    file=$(echo "$file" | sed 's/b\///')
                    # Check if the original and reject files exist
                    if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                      echo "Restoring original file: $file"
                      mv -f "$file.orig" "$file"
                      rm "$file.rej"
                    fi
                  done < "$temp_file"

                  # Remove the temporary file
                  rm "$temp_file"
                  rm -f php81-${bugid}.patch
                  exit 1
              fi
          elif [[ ! -f "php81-${bugid}.patch" ]]; then
              echo
              echo "Patching failed for bug #${bugid}"
              echo "Patch file not found: $CUR_DIR/patches/php/php81-${bugid}.patch"
              exit 1
          else
              echo "php81-${bugid}.patch patch file already applied"
          fi
      done
  fi
  if [[ "$PHP_PATCH" = [yY] && "$PHPVER_ID" -ge '80237' && "$PHPVER_ID" -le '80299' ]]; then
      # for 8.2.37 and later: PHP 8.2 EOL backports (8.2.37 is the final 8.2 release)
      phpeighttwo_bugids=''

      for bugid in $phpeighttwo_bugids; do
          if [[ ! -f "php8237-${bugid}.patch" && -f "$CUR_DIR/patches/php/php8237-${bugid}.patch" ]]; then
              echo
              if [[ "$bugid" != 'php-openssl-cert' ]]; then
                  echo "Patching PHP 8.2.x for bug #${bugid}"
                  echo "https://bugs.php.net/bug.php?id=${bugid}"
              fi
              echo

              # Copy the patch file
              cp -a $CUR_DIR/patches/php/php8237-${bugid}.patch php8237-${bugid}.patch || { patch_status=$?; rm -f php8237-${bugid}.patch; exit "$patch_status"; }
              dos2unix php8237-${bugid}.patch || { patch_status=$?; rm -f php8237-${bugid}.patch; exit "$patch_status"; }

              # Attempt to apply the patch
              patch_out=$(patch -p1 < php8237-${bugid}.patch 2>&1)
              patch_rc=$?
              printf '%s\n' "$patch_out"
              if [[ "$patch_rc" -eq 0 ]]; then
                  echo "Patch applied successfully for bug #${bugid}"
              elif php_patch_news_only_reject "php8237-${bugid}.patch" "$patch_rc" "$patch_out"; then
                  echo "NEWS-only reject for bug #${bugid}: code hunks applied, keeping original NEWS"
                  [[ -f NEWS.orig ]] && mv -f NEWS.orig NEWS
                  rm -f NEWS.rej
              else
                  echo "Patching failed for bug #${bugid}"

                  # Check each target file for .orig and .rej files
                  # Create a temporary file
                  temp_file=$(mktemp)

                  # Use grep to find the necessary information and store it in the temporary file
                  grep -oP '(?<=\+\+\+ )[^\s]+' "php8237-${bugid}.patch" > "$temp_file"

                  # Read from the temporary file
                  while read -r file; do
                    # Remove the 'b/' prefix from the filename
                    file=$(echo "$file" | sed 's/b\///')
                    # Check if the original and reject files exist
                    if [[ -f "$file.orig" && -f "$file.rej" ]]; then
                      echo "Restoring original file: $file"
                      mv -f "$file.orig" "$file"
                      rm "$file.rej"
                    fi
                  done < "$temp_file"

                  # Remove the temporary file
                  rm "$temp_file"
                  rm -f php8237-${bugid}.patch
                  exit 1
              fi
          elif [[ ! -f "php8237-${bugid}.patch" ]]; then
              echo
              echo "Patching failed for bug #${bugid}"
              echo "Patch file not found: $CUR_DIR/patches/php/php8237-${bugid}.patch"
              exit 1
          else
              echo "php8237-${bugid}.patch patch file already applied"
          fi
      done
  fi

  if [[ "$PHPVER_ID" -eq '80226' ]]; then
    phpeight_bugids='revert-gmp'

    for bugid in $phpeight_bugids; do
      if [[ ! -f "php8226-${bugid}.patch" && -f "$CUR_DIR/patches/php/php8226-${bugid}.patch" ]]; then
        echo
        echo "Patching PHP 8.0.x for bug #${bugid}"
        echo "https://bugs.php.net/bug.php?id=${bugid}"
        echo

        # Copy the patch file
        cp -a $CUR_DIR/patches/php/php8226-${bugid}.patch php8226-${bugid}.patch || { patch_status=$?; rm -f php8226-${bugid}.patch; exit "$patch_status"; }
        dos2unix php8226-${bugid}.patch || { patch_status=$?; rm -f php8226-${bugid}.patch; exit "$patch_status"; }

        # Attempt to apply the patch
        patch -p1 < php8226-${bugid}.patch
        if [[ $? -ne 0 || $(find . -name "*.rej" | wc -l) -ne 0 ]]; then
          echo "Patching failed for bug #${bugid}"
          
          # Revert changes
          temp_file=$(mktemp)
          grep -oP '(?<=\+\+\+ )[^\s]+' "php8226-${bugid}.patch" > "$temp_file"
          while read -r file; do
            file=$(echo "$file" | sed 's/b\///')
            if [[ -f "$file.orig" && -f "$file.rej" ]]; then
              echo "Restoring original file: $file"
              mv -f "$file.orig" "$file"
              rm "$file.rej"
            fi
          done < "$temp_file"
          rm "$temp_file"
          rm -f php8226-${bugid}.patch
          exit 1
        else
          echo "Patch applied successfully for bug #${bugid}"
        fi
      elif [[ ! -f "php8226-${bugid}.patch" ]]; then
        echo
        echo "Patching failed for bug #${bugid}"
        echo "Patch file not found: $CUR_DIR/patches/php/php8226-${bugid}.patch"
        exit 1
      else
        echo "php8226-${bugid}.patch patch file already applied"
      fi
    done
  fi

  if [[ "$PHPVER_ID" -eq '80314' ]]; then
    phpeight_bugids='revert-gmp'

    for bugid in $phpeight_bugids; do
      if [[ ! -f "php8314-${bugid}.patch" && -f "$CUR_DIR/patches/php/php8314-${bugid}.patch" ]]; then
        echo
        echo "Patching PHP 8.0.x for bug #${bugid}"
        echo "https://bugs.php.net/bug.php?id=${bugid}"
        echo

        # Copy the patch file
        cp -a $CUR_DIR/patches/php/php8314-${bugid}.patch php8314-${bugid}.patch || { patch_status=$?; rm -f php8314-${bugid}.patch; exit "$patch_status"; }
        dos2unix php8314-${bugid}.patch || { patch_status=$?; rm -f php8314-${bugid}.patch; exit "$patch_status"; }

        # Attempt to apply the patch
        patch -p1 < php8314-${bugid}.patch
        if [[ $? -ne 0 || $(find . -name "*.rej" | wc -l) -ne 0 ]]; then
          echo "Patching failed for bug #${bugid}"
          
          # Revert changes
          temp_file=$(mktemp)
          grep -oP '(?<=\+\+\+ )[^\s]+' "php8314-${bugid}.patch" > "$temp_file"
          while read -r file; do
            file=$(echo "$file" | sed 's/b\///')
            if [[ -f "$file.orig" && -f "$file.rej" ]]; then
              echo "Restoring original file: $file"
              mv -f "$file.orig" "$file"
              rm "$file.rej"
            fi
          done < "$temp_file"
          rm "$temp_file"
          rm -f php8314-${bugid}.patch
          exit 1
        else
          echo "Patch applied successfully for bug #${bugid}"
        fi
      elif [[ ! -f "php8314-${bugid}.patch" ]]; then
        echo
        echo "Patching failed for bug #${bugid}"
        echo "Patch file not found: $CUR_DIR/patches/php/php8314-${bugid}.patch"
        exit 1
      else
        echo "php8314-${bugid}.patch patch file already applied"
      fi
    done
  fi

  if [[ "$PHPVER_ID" -eq '80401' ]]; then
    phpeight_bugids='revert-gmp'

    for bugid in $phpeight_bugids; do
      if [[ ! -f "php841-${bugid}.patch" && -f "$CUR_DIR/patches/php/php841-${bugid}.patch" ]]; then
        echo
        echo "Patching PHP 8.0.x for bug #${bugid}"
        echo "https://bugs.php.net/bug.php?id=${bugid}"
        echo

        # Copy the patch file
        cp -a $CUR_DIR/patches/php/php841-${bugid}.patch php841-${bugid}.patch || { patch_status=$?; rm -f php841-${bugid}.patch; exit "$patch_status"; }
        dos2unix php841-${bugid}.patch || { patch_status=$?; rm -f php841-${bugid}.patch; exit "$patch_status"; }

        # Attempt to apply the patch
        patch -p1 < php841-${bugid}.patch
        if [[ $? -ne 0 || $(find . -name "*.rej" | wc -l) -ne 0 ]]; then
          echo "Patching failed for bug #${bugid}"
          
          # Revert changes
          temp_file=$(mktemp)
          grep -oP '(?<=\+\+\+ )[^\s]+' "php841-${bugid}.patch" > "$temp_file"
          while read -r file; do
            file=$(echo "$file" | sed 's/b\///')
            if [[ -f "$file.orig" && -f "$file.rej" ]]; then
              echo "Restoring original file: $file"
              mv -f "$file.orig" "$file"
              rm "$file.rej"
            fi
          done < "$temp_file"
          rm "$temp_file"
          rm -f php841-${bugid}.patch
          exit 1
        else
          echo "Patch applied successfully for bug #${bugid}"
        fi
      elif [[ ! -f "php841-${bugid}.patch" ]]; then
        echo
        echo "Patching failed for bug #${bugid}"
        echo "Patch file not found: $CUR_DIR/patches/php/php841-${bugid}.patch"
        exit 1
      else
        echo "php841-${bugid}.patch patch file already applied"
      fi
    done
  fi

  # Check if the system is CentOS 7 and PHP version is 8.3.16 or higher
  if [[ "$CENTOS_SEVEN" -eq '7' && "$PHPVER_ID" -ge '80316' ]]; then
    if [ "$phpver" ]; then
      C7_FFI_PHP_VERSION="$phpver"
    else
      C7_FFI_PHP_VERSION="$PHP_VERSION"
    fi
    C7_FFI_PHP_VERSION_SHORT="8316"
    
    # List of bug IDs to patch
    phpseven_ffi_bugids='ffi-c7'

    for bugid in $phpseven_ffi_bugids; do
      # Define paths for the patch file - try version-specific first, then fallback to 8.3.16
      patch_source="$CUR_DIR/patches/php/php${C7_FFI_PHP_VERSION_SHORT}-${bugid}.patch"
      
      # If version-specific patch doesn't exist, use the 8.3.16 patch as fallback
      if [[ ! -f "$patch_source" ]]; then
        patch_source="$CUR_DIR/patches/php/php8316-${bugid}.patch"
        echo "Version-specific patch not found, using php8316-${bugid}.patch as fallback."
      fi
      
      patch_target="php${C7_FFI_PHP_VERSION_SHORT}-${bugid}.patch"

      # Verify that the patch file exists
      if [[ ! -f "$patch_source" ]]; then
        echo "Patch file $patch_source does not exist. Skipping patch for bug #${bugid}."
        continue
      fi

      # Define the target file to check for the patch's unique identifier - using dynamic version
      target_file="${DIR_TMP}/php-${C7_FFI_PHP_VERSION}/ext/ffi/ffi.c"
      
      # Check if target file exists
      if [[ ! -f "$target_file" ]]; then
        echo "Target file $target_file does not exist. Skipping patch for bug #${bugid}."
        continue
      fi

      # Check if the patch has already been applied by searching for the unique macro
      if grep -q "ZEND_STRNCMP" "$target_file"; then
        echo "Patch php${C7_FFI_PHP_VERSION_SHORT}-${bugid}.patch has already been applied. Skipping."
        continue
      fi

      echo
      echo "Applying patch php${C7_FFI_PHP_VERSION_SHORT}-${bugid}.patch for CentOS 7 with glibc 2.17"
      echo "Related Issue: https://github.com/php/php-src/issues/17498"
      echo

      # Copy the patch file to the PHP source directory
      cp -a "$patch_source" "$patch_target" || { patch_status=$?; rm -f "$patch_target"; exit "$patch_status"; }
      
      # Convert Windows line endings to Unix if necessary
      dos2unix "$patch_target" > /dev/null 2>&1 || { patch_status=$?; rm -f "$patch_target"; exit "$patch_status"; }

      # Attempt to apply the patch with the -N flag to ignore already applied patches
      patch -N -p1 < "$patch_target"

      # Check if the patch was applied successfully
      if [[ $? -eq 0 ]]; then
        echo "Patch php${C7_FFI_PHP_VERSION_SHORT}-${bugid}.patch applied successfully."
      else
        echo "Failed to apply patch php${C7_FFI_PHP_VERSION_SHORT}-${bugid}.patch for bug #${bugid}."
        
        # Check for any rejected hunks and attempt to revert changes
        if [[ -f "*.rej" ]]; then
          echo "Reverting changes due to patch failure..."
          
          # Revert using the original file backup if available
          for file in *.orig; do
            if [[ -f "$file" ]]; then
              original_file="${file%.orig}"
              echo "Restoring original file: $original_file"
              mv -f "$file" "$original_file"
            fi
          done
          
          # Remove any .rej files
          rm -f *.rej
        fi
        rm -f "$patch_target"
        exit 1
      fi

      # Clean up the copied patch file
      rm -f "$patch_target"
    done
  else
    echo "System is not CentOS 7 or PHP version is below 8.3.16. No patches applied."
  fi

  # CentOS 7 / OpenSSL 1.0.2 compat shim for ext/openssl/xp_ssl.c
  # Upstream PHP (commit 19255f4b78) backported OpenSSL 4.0 compatibility
  # changes that switched xp_ssl.c GEN_IPADD to ASN1_STRING_get0_data(),
  # which is OpenSSL 1.1.0+. CentOS 7 ships OpenSSL 1.0.2k which lacks the
  # accessor. Confirmed affected on first detection: PHP 8.2.31 and 8.3.31.
  # PHP-8.4 and PHP-8.5 branch HEADs also carry the regression (next point
  # releases will fail). Detection is content-based so it auto-handles
  # future point releases and stops applying once upstream lands a proper
  # shim.
  if [[ "$CENTOS_SEVEN" -eq '7' ]]; then
    if [ "$phpver" ]; then
      C7_OPENSSL_PHP_VERSION="$phpver"
    else
      C7_OPENSSL_PHP_VERSION="$PHP_VERSION"
    fi

    patch_source="$CUR_DIR/patches/php/php82-openssl102-xp_ssl-asn1.patch"
    patch_target="php82-openssl102-xp_ssl-asn1.patch"
    target_file="${DIR_TMP}/php-${C7_OPENSSL_PHP_VERSION}/ext/openssl/xp_ssl.c"
    php_openssl_h="${DIR_TMP}/php-${C7_OPENSSL_PHP_VERSION}/ext/openssl/php_openssl.h"

    if [[ ! -f "$patch_source" ]]; then
      echo "Patch file $patch_source does not exist. Skipping openssl102 xp_ssl shim."
    elif [[ ! -f "$target_file" ]]; then
      echo "Target file $target_file does not exist. Skipping openssl102 xp_ssl shim."
    elif grep -Eq 'static[[:space:]].*ASN1_STRING_get0_data[[:space:]]*\(' "$target_file" \
         || grep -q 'Centmin Mod local compat shim for CentOS 7 / OpenSSL 1.0.2' "$target_file"; then
      echo "Patch php82-openssl102-xp_ssl-asn1.patch has already been applied. Skipping."
    elif [[ -f "$php_openssl_h" ]] && grep -Eq 'static[[:space:]].*ASN1_STRING_get0_data[[:space:]]*\(' "$php_openssl_h"; then
      # Upstream may eventually move the shim into php_openssl.h shared header.
      # If so, applying our xp_ssl.c-local shim would duplicate the declaration.
      echo "Upstream php_openssl.h already declares ASN1_STRING_get0_data. Skipping local xp_ssl.c shim."
    elif ! { grep -q 'GEN_IPADD' "$target_file" && grep -q 'ASN1_STRING_get0_data' "$target_file"; }; then
      echo "Target xp_ssl.c does not contain the OpenSSL 4.0 backport regression. Skipping openssl102 xp_ssl shim."
    else
      echo
      echo "Applying patch php82-openssl102-xp_ssl-asn1.patch for CentOS 7 / OpenSSL 1.0.2 (PHP $C7_OPENSSL_PHP_VERSION xp_ssl.c)"
      echo

      cp -a "$patch_source" "$patch_target" || { patch_status=$?; rm -f "$patch_target"; exit "$patch_status"; }
      dos2unix "$patch_target" > /dev/null 2>&1 || { patch_status=$?; rm -f "$patch_target"; exit "$patch_status"; }

      patch -N -p1 < "$patch_target"

      if [[ $? -eq 0 ]]; then
        echo "Patch php82-openssl102-xp_ssl-asn1.patch applied successfully."
      else
        echo "Failed to apply patch php82-openssl102-xp_ssl-asn1.patch."
        rm -f "$patch_target"
        exit 1
      fi

      rm -f "$patch_target"
    fi

    php_el7_src_shims "${DIR_TMP}/php-${C7_OPENSSL_PHP_VERSION}"
  fi

  # backport PHP 8.0 OpenSSL 3 compatibility for PHP 7.4
  # only compilation fixes but not 100% working as extensive changes
  # needed for 7.4 & 8.0 for compatibility
  # "$PHP_PATCH_OPENSSL_THREE" = [yY]
  if [[ "$CENTOS_EIGHT" -eq '8' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80000' ]]; then
    phpsevenfour_opensslthree_bugids='php74-snmp-openssl3 php74-openssl3'
    for bugid in $phpsevenfour_opensslthree_bugids; do
      echo "EL8 PHP 7.4 $bugid"
      ls -lAh "$CUR_DIR/patches/php/${bugid}.patch"
      if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 7.4 for ${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        dos2unix ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        patch -p1 < ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80000' ]]; then
    phpsevenfour_opensslthree_bugids='php74-snmp-openssl3 php74-openssl3'
    for bugid in $phpsevenfour_opensslthree_bugids; do
      echo "EL9 PHP 7.4 $bugid"
      ls -lAh "$CUR_DIR/patches/php/${bugid}.patch"
      if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 7.4 for ${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        dos2unix ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        patch -p1 < ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$CENTOS_TEN" -eq '10' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80000' ]]; then
    phpsevenfour_opensslthree_bugids='php74-snmp-openssl3 php74-openssl3'
    for bugid in $phpsevenfour_opensslthree_bugids; do
      echo "EL10 PHP 7.4 $bugid"
      ls -lAh "$CUR_DIR/patches/php/${bugid}.patch"
      if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 7.4 for ${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        dos2unix ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        patch -p1 < ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  # if [[ "$CENTOS_NINE" -eq '9' ]] && [[ "$PHPVER_ID" -ge '70400' && "$PHPVER_ID" -lt '80000' ]]; then
  #   phpsevenfour_opensslthree_bugids='php74-snmp-openssl3'
  #   for bugid in $phpsevenfour_opensslthree_bugids; do
  #     if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
  #       echo
  #       if [[ "$bugid" != 'php-openssl-cert' ]]; then
  #         echo "patching PHP 7.4 for ${bugid}"
  #       fi
  #       echo
  #       cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch
  #       dos2unix ${bugid}.patch
  #       patch -p1 < ${bugid}.patch
  #     fi
  #   done
  # fi
  # if [[ "$CENTOS_NINE" -eq '9' ]] && [[ "$PHPVER_ID" -ge '80000' && "$PHPVER_ID" -lt '80100' ]]; then
  #   # phar: switch to sha256 signature by default, backported from 8.1
  #   # phar: implement openssl_256 and openssl_512 for signatures, backported from 8.1
  #   # snmp: add sha256 / sha512 security protocol, backported from 8.1
  #   phpeightzero_opensslthree_bugids='php80-openssl3-phar-sha'
  #   for bugid in $phpeightzero_opensslthree_bugids; do
  #     if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
  #       echo
  #       if [[ "$bugid" != 'php-openssl-cert' ]]; then
  #         echo "patching PHP 8.0 for ${bugid}"
  #       fi
  #       echo
  #       cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch
  #       dos2unix ${bugid}.patch
  #       patch -p1 < ${bugid}.patch
  #     fi
  #   done
  # fi
  # backport PHP 8.0 OpenSSL 3 compatibility for PHP 8.0
  # only compilation fixes but not 100% working as extensive changes
  # needed for 7.4 & 8.0 for compatibility
  # "$PHP_PATCH_OPENSSL_THREE" = [yY]
  if [[ "$CENTOS_EIGHT" -eq '8' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '80000' && "$PHPVER_ID" -lt '80100' ]]; then
    phpeightzero_opensslthree_bugids='php80-snmp-openssl3 php80-openssl3-phar-sha php80-openssl3'
    for bugid in $phpeightzero_opensslthree_bugids; do
      echo "EL8 PHP 8.0 $bugid"
      ls -lAh "$CUR_DIR/patches/php/${bugid}.patch"
      if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 8.0 for ${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        dos2unix ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        patch -p1 < ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$CENTOS_NINE" -eq '9' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '80000' && "$PHPVER_ID" -lt '80100' ]]; then
    phpeightzero_opensslthree_bugids='php80-snmp-openssl3 php80-openssl3-phar-sha php80-openssl3'
    for bugid in $phpeightzero_opensslthree_bugids; do
      echo "EL9 PHP 8.0 $bugid"
      ls -lAh "$CUR_DIR/patches/php/${bugid}.patch"
      if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 8.0 for ${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        dos2unix ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        patch -p1 < ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$CENTOS_TEN" -eq '10' && "$PHP_PATCH_OPENSSL_THREE" = [yY] ]] && [[ "$PHPVER_ID" -ge '80000' && "$PHPVER_ID" -lt '80100' ]]; then
    phpeightzero_opensslthree_bugids='php80-snmp-openssl3 php80-openssl3-phar-sha php80-openssl3'
    for bugid in $phpeightzero_opensslthree_bugids; do
      echo "EL10 PHP 8.0 $bugid"
      ls -lAh "$CUR_DIR/patches/php/${bugid}.patch"
      if [[ ! -f "${bugid}.patch" && -f "$CUR_DIR/patches/php/${bugid}.patch" ]]; then
        echo
        if [[ "$bugid" != 'php-openssl-cert' ]]; then
          echo "patching PHP 8.0 for ${bugid}"
        fi
        echo
        cp -a $CUR_DIR/patches/php/${bugid}.patch ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        dos2unix ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
        patch -p1 < ${bugid}.patch || { patch_status=$?; rm -f ${bugid}.patch; exit "$patch_status"; }
      fi
    done
  fi
  if [[ "$PHPVER_ID" -ge '80100' && "$PHPVER_ID" -lt '80200' && -f Zend/zend_vm_gen.php ]]; then
    # patches that edit Zend/zend_vm_def.h ship the regenerated Zend/zend_vm_execute.h, so
    # keep the generated VM files newer than it. Otherwise make reruns zend_vm_gen.php with
    # the installed PHP, and PHP 8.5's built-in ZEND_VM_KIND constant breaks the 8.1 generator
    touch Zend/zend_vm_execute.h Zend/zend_vm_opcodes.c Zend/zend_vm_opcodes.h
  fi
  if [[ "$PHPVER_ID" -lt '80100' && "$FPM_MAX_SPAWN_RATE" -ge '32' && -f sapi/fpm/fpm/fpm_process_ctl.h ]]; then
    echo
    echo "adjust FPM_MAX_SPAWN_RATE for PHP-FPM"
    sed -i "s|FPM_MAX_SPAWN_RATE .*|FPM_MAX_SPAWN_RATE ($FPM_MAX_SPAWN_RATE)|" sapi/fpm/fpm/fpm_process_ctl.h || exit $?
    grep -in 'FPM_MAX_SPAWN_RATE' sapi/fpm/fpm/fpm_process_ctl.h
    echo
  fi
} 2>&1 | tee -a "${CENTMINLOGDIR}/patch_php_${DT}.log"
  local patch_pipeline_status=("${PIPESTATUS[@]}")
  [[ "${patch_pipeline_status[0]}" -eq 0 ]] || return "${patch_pipeline_status[0]}"
  return "${patch_pipeline_status[1]}"
}