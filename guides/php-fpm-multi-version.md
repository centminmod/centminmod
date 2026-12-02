# Multiple PHP-FPM Versions (PHP-FPM Slots)

Run an extra PHP version beside your main PHP, for example an end-of-life PHP 7.4 for an
older application while every other site runs PHP 8.5. Centmin Mod 141.00beta01 builds each
extra version, called a **PHP-FPM slot**, with the same source compile as centmin.sh menu 5
and runs it as its own PHP-FPM service. Each site chooses its PHP with one command.

## Overview

| Term | Meaning |
|------|---------|
| Primary PHP | The PHP that centmin.sh menu 5 installs and upgrades (`/usr/local/bin/php`, `php-fpm.service`, port 9000) |
| PHP-FPM slot | An extra PHP version `X.Y`, numbered `XY` (PHP 7.4 is slot `74`) |

```
nginx vhost ── include php.conf    ──▶ 127.0.0.1:9000  php-fpm.service    (primary PHP 8.5)
nginx vhost ── include php74.conf  ──▶ 127.0.0.1:9074  php74-fpm.service  (slot 74, PHP 7.4)
```

**Use a slot when:**
- an application needs an older PHP that you do not want as the primary PHP
- you want to test a site on a newer PHP before you upgrade the primary PHP

**What a slot gets:**
- every PHP extension that is compiled in by the menu 5 build (mysqli, pdo_mysql, curl, gd, intl,
  mbstring, sodium, zip, xsl and the rest), plus Zend OPcache;
- the PECL and addon extensions that the menu 5 settings turn on, built for the slot's PHP
  version: igbinary, redis, memcache, memcached, imagick, mailparse, timezonedb and mcrypt by
  default (and imap on PHP 8.4 and newer, unless the PHP is thread-safe), and mongodb, swoole, zopfli, brotli, lz4, lzf, zstd and
  the ionCube loader when their settings are on or you add them (see [PECL Extensions](#pecl-extensions));
- Centmin Mod's backported PHP security patches for end-of-life PHP versions, applied the same
  way as in menu 5.

**What a slot does not get yet:** a Unix socket (a slot listens on TCP), and the other extensions
menu 5 can build, such as the GeoIP and MaxMind DB (GeoIP2) extensions. See
[Limitations](#limitations).

## Requirements and Supported Versions

- Centmin Mod 141.00beta01 on x86_64 with systemd.
- A new slot's branch must differ from the primary PHP's branch. To change the primary PHP, use
  menu 5.

| OS | Slot versions | Notes |
|----|---------------|-------|
| EL8 (AlmaLinux/Rocky 8) | PHP 7.2 to 8.6 | system OpenSSL 1.1.1; 7.2/7.3 link the system ICU 60 |
| EL9 (AlmaLinux/Rocky 9) | PHP 7.4 to 8.6 | 7.4/8.0 use Centmin Mod's OpenSSL 1.1.1 in `/opt/openssl` and curl in `/opt/curl_php` |
| EL10 (AlmaLinux/Rocky 10) | PHP 7.4 to 8.6 | 7.4/8.0 use `/opt/openssl`; PHP 7.4 uses EPEL `enchant-devel` 1.6 |

PHP 7.2 and 7.3 cannot build on EL9 or EL10, because they do not support OpenSSL 3.

On EL8, a PHP 7.2 or 7.3 slot build installs the system `libicu-devel`, which replaces the Remi
`libicu73-devel` that the primary PHP builds with. When the slot build ends, phpslot reinstalls
the primary PHP's ICU package. The ICU runtime libraries that running PHP versions load stay
installed throughout.

WordPress 7 needs PHP 7.4 or newer, so menu 22 only offers slots of PHP 7.4+.

## Where a Slot Lives

| Item | Path (slot 74) |
|------|----------------|
| Binaries | `/usr/local/php74/bin/php`, `php-config`, `phpize`, `/usr/local/php74/sbin/php-fpm` |
| php.ini | `/usr/local/php74/lib/php.ini` (replaced on every slot build, like menu 5) |
| Extra ini files | `/etc/centminmod/php74.d/` (your own settings go in `zz-*.ini`) |
| PECL extensions | the slot's extension directory (`/usr/local/php74/bin/php-config --extension-dir`), ini files `/etc/centminmod/php74.d/<name>.ini` |
| PHP-FPM config | `/usr/local/php74/etc/php-fpm.conf` (pool `[www74]`, kept on upgrades) |
| Service | `php74-fpm.service`, listening on `127.0.0.1:9074` |
| Status / ping | `/phpstatus74`, `/phpping74` |
| Logs | `/var/log/php74-fpm/` and `/etc/logrotate.d/php74-fpm` |
| Registry | `/etc/centminmod/php-slots/74.conf` (version, port and the `EXTENSIONS=` list) |
| nginx includes | `/usr/local/nginx/conf/php74.conf`, `php74-wpsc.conf`, `php74-rediscache.conf` |

The primary PHP's files, `/etc/centminmod/php.d`, `php-fpm.service` and port 9000 are never
changed by slot commands. Like every `centmin-cli.sh` command, `phpslot` first runs Centmin Mod's
usual startup checks. They recreate `/etc/centminmod/php.d` if it is missing, and a one-off
maintenance fix among them can restart nginx and `php-fpm` once.

## Commands

All slot commands run through `centmin-cli.sh phpslot`:

```bash
cd /usr/local/src/centminmod
./centmin-cli.sh phpslot add 7.4.33              # build a new slot
./centmin-cli.sh phpslot upgrade 7.4.33          # rebuild a slot with a newer patch release
./centmin-cli.sh phpslot list                    # show slots
./centmin-cli.sh phpslot switch example.com 74   # serve a site from slot 74
./centmin-cli.sh phpslot switch example.com primary
./centmin-cli.sh phpslot sync                    # regenerate the slot nginx includes
./centmin-cli.sh phpslot ext 74                  # show slot 74's PECL extensions
./centmin-cli.sh phpslot ext 74 add redis        # rebuild slot 74's PECL extensions with redis added
./centmin-cli.sh phpslot ext 74 remove redis     # take one out again
./centmin-cli.sh phpslot remove 74               # delete a slot no site uses
```

### Add a slot

```bash
./centmin-cli.sh phpslot add 7.4.33
```

The build takes about as long as a menu 5 PHP build: about 3 minutes on 8 CPU threads, and less
on a rebuild when ccache is installed. The last lines look like this:

```
phpslot: building PHP 7.4.33 as slot 74 in /usr/local/php74
PHP slot 74: building PHP 7.4.33 into /usr/local/php74, ini scan dir /etc/centminmod/php74.d
PHP slot 74: pre-install check passed
PHP slot 74: installed in /usr/local/php74; phpslot starts php74-fpm next
Total PHP Upgrade Time: 173.865991471 seconds
phpslot: PHP 7.4.33 slot 74 is running as php74-fpm on 127.0.0.1:9074
phpslot: php.ini: /usr/local/php74/lib/php.ini, extra settings: /etc/centminmod/php74.d/zz-*.ini, logs: /var/log/php74-fpm
phpslot: PECL extensions: igbinary redis memcache memcached imagick mailparse timezonedb mcrypt
```

What happens:
1. The request is checked first: the OS, the version, the primary PHP's branch, the port, and
   the custom_config.inc settings that would put slot files elsewhere (a changed
   `CONFIGSCANBASE`, directory options in `PHP_EXTRAOPTS`). A refused request changes no slot
   files.
2. The slot's files are prepared and the menu 5 build runs with the slot's prefix and ini scan
   dir. Before `make install`, the build checks that every install path is under
   `/usr/local/php74`.
3. The slot's port is reserved, then its service is written, started and checked: the
   service's own main process, running the slot's binary at that version, must listen on the
   port. Only then is the service enabled and the slot recorded.

If the build fails, no service is written. If the new service does not start, cannot be enabled
and recorded, or the add is interrupted (Ctrl-C, Ctrl-Z, a hangup), the service is removed again. Either way the files stay in `/usr/local/php74` so you
can look at them, and the same `phpslot add` command can be rerun. A new slot gets its nginx
includes (`php74.conf` and the others) as soon as it is recorded.

The slot build log is the normal PHP upgrade log in `/root/centminlogs/`.

### List slots

```
./centmin-cli.sh phpslot list
SLOT  VERSION    PORT   STATE      PREFIX
74    7.4.33     9074   active     /usr/local/php74
```

Slot files that phpslot made but that have no registry entry, for example after a failed add,
show as `orphan`. A `/usr/local/phpXY` or `phpXY-fpm.service` from another program is not listed.

### Upgrade a slot

```bash
./centmin-cli.sh phpslot upgrade 7.4.33
```

This rebuilds the slot and its PECL extensions with the same source compile and restarts only
`php74-fpm`. The current
build is copied aside first, to `/usr/local/php74.phpslot-prev` and
`/etc/centminmod/php74.d.phpslot-prev`, so the upgrade needs that much free disk space. If the
build fails, is interrupted, or the new build does not start, the previous build is put back and
the slot runs on it again. An interrupt after the new build is running and recorded keeps the new
build.

If an earlier upgrade or `phpslot ext` change stopped before its copy was put back (for example,
the server lost power), the next upgrade or `ext` change is refused and prints one restore
command: it puts back each copy that is left, then the registry as it was (when that marker is
complete), then restarts the slot; each step runs only if the one before it worked, and a copy
already put back is skipped, so the command is safe to run again. Check the copy first.
While a build runs, phpslot keeps a copy of the registry in `/etc/centminmod/php-slots/.74.tx`,
which marks the copies as the good build until the new build is recorded. Leftover copies without
that marker are dropped by themselves when the slot runs its recorded version: they come from a
recorded build whose cleanup was cut short, a copy cut short before the marker was written, or an
older phpslot.

To stop a slot build, press Ctrl-C (or Ctrl-Z) in its terminal: the build stops and the slot is
put back. A `kill` sent to the phpslot process alone takes effect only after the child build
finishes; the build is then rolled back as well.

A slot can still be upgraded after the primary PHP has moved to the same branch through menu 5.

### Remove a slot

```bash
./centmin-cli.sh phpslot remove 74
```

Removal is refused while any nginx vhost still uses the slot:

```
phpslot: slot 74 still serves these nginx files; switch the sites back to the primary PHP first:
  /usr/local/nginx/conf/conf.d/example.com.conf
  /usr/local/nginx/conf/wpincludes/example.com/wpsecure_example.com.conf
```

It also reads the full nginx configuration with `nginx -T`. If nginx loads `php74.conf` (or
`-wpsc`, `-rediscache`) from anywhere, through a wildcard include too, or any loaded file passes
PHP to `127.0.0.1:9074`, removal stops and lists those files.

The slot's `php.ini`, scan dir, `php-fpm.conf`, service file and any service drop-in directory,
plus the scan dir copy, `php.ini`, `php-fpm.conf` and registry marker an unfinished upgrade left,
are then archived in `/root/centminlogs/phpslot/php74-removed-<date>.tar.gz`. If the archive
cannot be written or read back, nothing is removed. Otherwise phpslot stops and disables the
service; if it does not stop, it is enabled again and nothing else is removed. Then it deletes
the registry entry, the slot prefix, its scan dir, logs and nginx includes, any copies or marker
an unfinished upgrade left, the slot's PECL build dir `/svr-setup/phpslot74-ext`, and
`/svr-setup/phpslot74-nocache` (the stand-in `ccache` that `phpslot ext` uses when ccache is not
installed). A
`php74-fpm.service` that phpslot did not write is left alone, and removal is refused while such a
service is running.

## Switching a Site to a Slot

```bash
./centmin-cli.sh phpslot switch example.com 74
```

The slot can also be given as `7.4`. This changes the site's PHP include lines in `conf.d/example.com.conf`,
`conf.d/example.com.ssl.conf` and `wpincludes/example.com/*.conf` from `php.conf` to `php74.conf`.
The same applies to `php-wpsc.conf` and `php-rediscache.conf`, including commented alternatives.
An HTTPS-default vhost, which has only `conf.d/example.com.ssl.conf`, is switched the same way.
For WordPress sites it also updates:

- the FastCGI cache include `wpincludes/example.com/php-fastcgicache.conf`, which gets the slot's
  address. Its original `fastcgi_pass` line is stored in
  `/root/centminlogs/phpslot/example.com.fcgi-orig` once the switch has worked, and put back
  when you switch back (a trailing `#` comment on it is kept). If that file is gone, or does not
  hold a single `fastcgi_pass` line to a backend that is not a slot, switching back restores the
  stock `wpfcgi_cache_php` upstream. The cache include must have exactly one `fastcgi_pass`
- `/root/tools/wp_updater_example.com.sh`, so its WP-CLI runs and PHP-FPM reloads use the slot

Then `nginx -t` runs. If the test fails, every changed file is restored and nothing is reloaded.
On success, nginx is reloaded. If the reload fails, the files are restored too, so they match the
configuration nginx is still running; fix nginx and run the switch again. When nginx is not
running, the files are switched and the change applies when nginx starts. An interrupted switch
(Ctrl-C) restores the files. The files as they were before each switch are kept in
`/root/centminlogs/phpslot/switch-example.com-<date>-<id>.tar.gz`.

To go back:

```bash
./centmin-cli.sh phpslot switch example.com primary
```

Switching back restores the site's files byte for byte.

**FastCGI cache and Redis cache sites:** the cache key has no PHP version in it, so pages that
are already cached keep the previous PHP's output until they expire. Purge the site's cache
after a switch if you need the change at once. To check which PHP serves the site, request a
page that is not cached, for example with a query string.

**Non-WordPress vhosts** (menu 2, `nv`): create the vhost as usual, then switch it.

### The slot nginx includes

`phpXY.conf`, `phpXY-wpsc.conf` and `phpXY-rediscache.conf` are copies of `php.conf`,
`php-wpsc.conf` and `php-rediscache.conf` in which only the `fastcgi_pass` line changes to
`127.0.0.1:90XY`. Each starts with a `# generated by centmin-cli.sh phpslot` line. They are
regenerated by `phpslot sync`, and automatically when centmin.sh or centmin-cli.sh starts and
`php.conf` has changed.

The copy needs a stock `php.conf` with exactly one `fastcgi_pass` line, pointing at `dft_php`,
`127.0.0.1:9000` or a Unix socket. A customised `php.conf` is reported, not copied. An existing
`php74.conf` that does not start with that generated line is yours: phpslot reports it and leaves
it alone, so move it aside to let phpslot manage the file. Until you do, switching a site to
that slot is refused.

## WordPress (centmin.sh menu 22)

When at least one running slot of PHP 7.4 or newer exists, menu 22 asks which PHP the new site
should use before it starts:

```
PHP-FPM slots: 74 (PHP 7.4.33)
PHP for this WordPress site - enter a slot number, or press Enter for the primary PHP:
```

Press Enter for the primary PHP. With no slots, menu 22 behaves exactly as before and asks
nothing new.

To choose without the question, for example in scripted installs, set this in
`/etc/centminmod/custom_config.inc`:

```bash
WP_PHPSLOT='74'        # or '7.4', or 'primary'
```

For a site on a slot, menu 22:
- runs its PHP preflight against the slot: the slot's include, port, CLI PHP and running php-fpm
  binary must all check out, and the include must pass PHP to the slot only
- runs WP-CLI on the slot's PHP
- switches the vhost to the slot after it has been created, then restarts the slot's
  `php74-fpm` instead of the primary `php-fpm`

The final switch waits up to 2 minutes for another `phpslot` command to finish, and reloads
nginx itself. If it fails, for example while a `phpslot` build holds the lock, the site stays
on the primary PHP, menu 22 finishes as usual, and it prints the `phpslot switch` command to move
the site later. It also warns if the primary PHP is older than PHP 7.4, because the preflight
checked the slot, not the primary.

The slot choice applies to every cache mode: Cache Enabler, Redis, Super Cache and FastCGI cache
have all been tested end to end.

The WordPress configuration check that runs when centmin.sh or centmin-cli.sh starts updates a
site on a slot like one on the primary PHP. It accepts the slot's `phpXY` includes and its
`127.0.0.1:90XY` FastCGI cache backend, and the files it updates keep them, so the site stays on
its slot. The `phpXY` include files must be phpslot's own copies (see
[The slot nginx includes](#the-slot-nginx-includes)); a site that uses a changed copy is left
alone, as a customised site is.

## Per-Slot PHP Settings

The slot reads its own `php.ini` and `/etc/centminmod/phpXY.d/*.ini`, never the primary's
`/etc/centminmod/php.d`. Put your own settings in a file that sorts last, so slot builds do not
overwrite them:

```bash
cat > /etc/centminmod/php74.d/zz-custom.ini <<'EOF'
memory_limit = 512M
max_execution_time = 120
EOF
systemctl reload php74-fpm
/usr/local/php74/bin/php --ini
```

PHP-FPM pool settings are in `/usr/local/php74/etc/php-fpm.conf`. Upgrades keep this file.

**OPcache:** a new slot starts with the primary PHP's `opcache.memory_consumption`, and its
`opcache.interned_strings_buffer` is capped at a quarter of that; the next `phpslot upgrade`
applies the same cap to an existing slot. A slot added by an earlier version of phpslot may have
80 MB with a 64 MB interned strings buffer, which leaves no room for
scripts. Check it, and raise it if `free_memory` is near zero:

```bash
cat > /etc/centminmod/php74.d/zz-opcache.ini <<'EOF'
opcache.memory_consumption = 256
opcache.interned_strings_buffer = 32
EOF
systemctl restart php74-fpm
```

## PECL Extensions

A slot gets the PECL extensions that these menu 5 settings in `custom_config.inc` turn on, with
the same defaults a menu 5 build of the primary PHP uses (a slot reads only these, not
`PHPIMAGICK_ALWAYS` or the primary's other extension detection):

| Extension | Setting | Default |
|-----------|---------|---------|
| igbinary | `IGBINARY_INSTALL` | `y` |
| redis | `PHPREDIS` | `y` |
| memcache | `PHP_MEMCACHE` | `y` |
| memcached | `PHP_MEMCACHED` | `y` |
| imagick | `PHPIMAGICK` | `y` |
| mailparse | `PHPMAILPARSE` | `y` |
| imap (PHP 8.4 and newer) | `PHPIMAP` | `y` |
| timezonedb | `PHPTIMEZONEDB` | `y` |
| mcrypt | `PHP_MCRYPTPECL` | `y` |
| mongodb | `PHPMONGODB` | `n` |
| swoole | `PHPSWOOLE` | `n` |
| zopfli | `PHPZOPFLI` | `n` |
| brotli | `PHP_BROTLI` | `n` |
| lz4 | `PHP_LZFOUR` | `n` |
| lzf | `PHP_LZF` | `n` |
| zstd | `PHP_ZSTD` | `n` |
| ioncube (the ionCube loader) | `PHPIONCUBE` | `n` |

They are built by the same installers as menu 5, with the versions menu 5 uses for that PHP
version; mcrypt and the ionCube loader by the menu 5 addon scripts (`addons/php72-mcrypt.sh`
to `addons/php74-mcrypt.sh` for PHP 7.x, `addons/php80-mcrypt.sh` for PHP 8.x, and
`addons/ioncube.sh`). Each one is built against the
slot's own `phpize` and `php-config` (the ionCube loader is copied, not built), and goes into the
slot's extension directory with its ini file in `/etc/centminmod/php74.d`. The primary PHP's extensions and its PHP-FPM are not touched.
redis is built with igbinary support as in menu 5: only when the slot has igbinary too, and on
PHP 7.4 and newer only with `PHPREDIS_IGBINARY='y'`. Slots always use the source builds (PECL
or git), even with `PHP_PIE_INSTALL='y'`; only the ionCube loader is a binary.

The ionCube loader is a binary that `addons/ioncube.sh` downloads from ioncube.com (the current
release, as in menu 5). It is copied to the slot's extension directory as `ioncube.so` and loaded
by `ioncube.ini` with `zend_extension`, which sorts before the OPcache ini so the loader starts
first. A slot built thread-safe (`--enable-zts` in `PHP_EXTRAOPTS`) gets ionCube's `_ts` loader.
PHP reports it as `ionCube Loader`; phpslot commands call it `ioncube`.

**Which list is used:**
- A new slot gets the extensions whose settings are on when you add it.
- The list the slot ends up with is recorded as `EXTENSIONS=` in
  `/etc/centminmod/php-slots/74.conf`. Every `phpslot upgrade` rebuilds that list against the
  new PHP build, so a later change to the settings does not change an existing slot.
- A slot added before phpslot built PECL extensions has no `EXTENSIONS=` line. Its next
  `phpslot upgrade` builds the extensions whose settings are on, plus any of those in the table
  that its scan dir already enables as `<name>.ini` (or set aside as `<name>.ini.missing-so`). A
  `phpslot ext` change on such a slot records its current list instead, set-aside ones included.
  Either one stops, with nothing changed, when that list holds an extension phpslot does not
  build for the slot's PHP (one you built by hand, such as swoole on PHP 7.4): take it out first
  with `phpslot ext 74 remove <name>`, which is always allowed for such an extension. An
  extension loaded from another ini file (no `<name>.ini`) is not phpslot's: it is neither
  rebuilt nor removed, even when its setting is on (phpslot says so and
  leaves it in place; an upgrade still strips debug symbols from every `.so`, as menu 5 does).
- On an upgrade or `ext add` of a slot with an `EXTENSIONS=` line, a `<name>.ini` you added for
  a name the list does not hold is left as it is, with a note. `phpslot ext 74 add <name>` hands
  it to phpslot.

**Show and change a slot's extensions:**

```bash
./centmin-cli.sh phpslot ext 74
```

```
slot 74 (PHP 7.4.33) PECL extensions: igbinary redis memcache memcached imagick mailparse timezonedb mcrypt
  igbinary    loaded
  redis       loaded
  ...
phpslot can build for PHP 7.4: igbinary redis memcache memcached imagick mailparse timezonedb mongodb zopfli brotli lz4 lzf zstd mcrypt ioncube
```

An extension whose ini a build set aside (its `.so` was gone) shows as
`NOT LOADED (parked as <name>.ini.missing-so: the next phpslot upgrade rebuilds it)`. It stays
in the slot's list; `phpslot ext 74 remove <name>` takes it out.

```bash
./centmin-cli.sh phpslot ext 74 remove imagick
./centmin-cli.sh phpslot ext 74 add imagick
```

`ext add` rebuilds the slot's PECL extensions (the recorded ones plus the new one), not PHP
itself. It is refused if the slot already loads that extension from another ini file (one you
built yourself), since a second copy would load twice. `ext remove` only takes the one extension
out, with no rebuild: it is refused if the extension still loads from another ini file, or if a
module that loaded before no longer loads without it (redis built with igbinary, whether phpslot
or you built redis). That check uses the slot's `php` command line, so a module that only a
`php-fpm` pool loads (`php_admin_value[extension]`) is not covered. A kept extension that
did not load before is reported and does not block the removal. Both then restart `php74-fpm`. Like an upgrade, they copy the slot
aside first, and they put it back if a step fails, is interrupted, or the slot does not start
again.

phpslot writes the `<name>.ini` files of its extensions anew on every upgrade and `ext add`:
keep your own extension settings in a `zz-*.ini` file.

**System libraries:** the extension builds never remove or update the system libraries these
extensions use, because the primary PHP links the same ones. (The compiler setup and the EL8 ICU
step described above work as in a menu 5 build.) Three installers add a build package that is
missing, as in menu 5. A `-devel` package requires the exact version of its library, so a slot
build asks for the one that matches the installed library, and never for a newer one that would
upgrade it:
- mcrypt installs `libmcrypt-devel`, plus `libmcrypt` when that is not installed either (from
  REMI on EL10, and EPEL, EPEL testing and REMI on EL8 and EL9). Centmin Mod installs both with
  the primary PHP, so a slot usually finds them in place.
- swoole installs `brotli-devel`. If it cannot be installed, swoole builds without brotli
  compression, as in menu 5.
- imap installs `uw-imap-devel` at the version of the installed `libc-client` (from REMI on EL9
  and EL10, EPEL on EL8). With `PHPIMAP=y`, Centmin Mod installs both with the primary PHP.

If rpm cannot report one installed version of the library (an rpm database error), or no
`-devel` package of that exact version is available (the library came from a repository
that has since dropped that release, or from local packages such as the patched brotli that
`tools/phpfpm-brotli.sh` installs), phpslot installs nothing for it: mcrypt is then not built
(an upgrade or `ext add` that needs it fails, and the slot is left as it was), swoole builds
without brotli compression, and imap is not built, with the same failure rules as mcrypt.
Installing the matching `-devel` package yourself lets the next attempt build it.

imagick needs the ImageMagick development headers, and memcached needs libmemcached. Both are
installed when the primary PHP has those extensions (imagick through centmin.sh menu 15). If a
library an extension needs is missing:
- a build from the settings (below) skips that extension and says so;
- an extension already in the slot's `EXTENSIONS=` list, or one asked for with
  `phpslot ext 74 add`, makes the command fail, and the slot is left as it was.

redis is built with zstd and lz4 compression support only when `libzstd-devel` and `lz4-devel`
are already installed; a menu 5 build installs them, a slot build does not and says so. The zstd,
lz4, lzf and zopfli extensions build the library copy they bundle, so a slot build skips the
steps a menu 5 build adds for them: the `zstd` command line tool, the system lz4 library from git,
and the `liblzf` and `zopfli` packages.

**Version limits:** an extension that menu 5 does not build for a PHP version (or, for imap, a
thread-safe build) is skipped for a slot of that version too, and `phpslot ext 74 add` refuses it before anything changes:

| Extension | Not built for |
|-----------|---------------|
| memcache | PHP 8.6 (no release yet; memcached is built) |
| mcrypt | PHP 8.6 (no release yet) |
| swoole | PHP 8.6 (no release yet), and PHP 7.2 to 8.0: the swoole releases with the upload file deletion fix (6.1.12 and 6.2.5) need PHP 8.1 or newer |
| ioncube | PHP 8.0 and 8.6 (no ionCube loader), and PHP 8.5: ionCube ships an 8.5 loader, but `addons/ioncube.sh` does not install it for 8.5 yet, for the primary PHP either |
| imap | PHP 7.2 to 8.3: imap is part of PHP itself there (built in when `PHPIMAP=y`), so phpslot does not build, record or delete an `imap.ini` on such a slot; and a thread-safe PHP 8.4 or newer slot (`--enable-zts` in `PHP_EXTRAOPTS`), because the PHP manual advises against imap with ZTS (a thread-safe PHP 7.2 to 8.3 slot still builds imap in when `PHPIMAP=y`) |

**When an extension fails** to build, is built but does not load, or is skipped for a missing
system library:
- **Built from the settings** (a new slot, or the first upgrade of a slot added before phpslot
  built extensions): the slot is built without that extension, and phpslot prints the
  `phpslot ext 74 add <name>` command to try it again later. A failed download counts as a
  failed build (the zstd extension falls back to the zstd copy it bundles when the pinned zstd
  release cannot be fetched). When memcached fails, a memcache that built is kept. An extension
  with no release for the slot's PHP whose `<name>.ini` is already in the scan dir (built by hand
  on a slot added before phpslot built extensions) stops the upgrade instead: phpslot never
  deletes it, and the slot is put back as it was. `phpslot ext 74 remove <name>` takes it out.
- **Already in the slot's `EXTENSIONS=` list**: `phpslot upgrade` fails and puts the previous
  build back, with all its extensions, so sites that use the extension keep working. Fix the
  cause and upgrade again, or run `phpslot ext 74 remove <name>` first (no rebuild) to upgrade
  without it.
- **`phpslot ext 74 add <name>`**: the command fails and the slot is left as it was.
- **timezonedb** only refreshes PHP's built-in timezone data, so as for the primary PHP a failed
  timezonedb build never stops an upgrade or `ext add`: the slot runs without it this time, and it
  stays in the list for the next one to try again.

## OpenSSL and curl for PHP 7.4 and 8.0

PHP 7.4 and 8.0 do not support OpenSSL 3. On EL9 and EL10 they link Centmin Mod's OpenSSL 1.1.1
in `/opt/openssl`, as a menu 5 build of those versions does. On EL9 they also link curl in
`/opt/curl_php`. Both are found through the binary's own runpath, so the service needs no
`LD_LIBRARY_PATH`:

```
/usr/local/php74/bin/php -r 'echo OPENSSL_VERSION_TEXT, " | ", curl_version()["ssl_version"], PHP_EOL;'
OpenSSL 1.1.1w  11 Sep 2023 | OpenSSL/3.5.9
```

`/opt/openssl` is shared by every PHP 7.4 and 8.0 on the server:

- When a PHP build has to rebuild it, a copy of the previous build is kept, and it is put back if
  the rebuild fails or is interrupted (a copy a killed build left is put back by the next build).
  If an installed PHP 7.4/8.0 no longer starts on the rebuilt OpenSSL, the copy is kept and the
  build prints the command that goes back to it.
- The rebuild replaces `/opt/openssl` in place. Running PHP-FPM services keep the libraries they
  loaded, but a PHP 7.4/8.0 service that starts during the rebuild (a few minutes) fails. Restart
  the other PHP 7.4/8.0 services afterwards so they load the rebuilt OpenSSL.
- An OpenSSL build into `/opt/openssl` that is not 1.1.1, for example by a menu 4 nginx build,
  stops while any PHP still links its libraries. A menu 4 build of OpenSSL 1.1.1 there keeps no
  copy of the previous build.

## Ports and Library Updates

**Ports:** slot ports are added to `net.ipv4.ip_local_reserved_ports` in
`/etc/sysctl.d/zz-centminmod-phpslots.conf`, together with the primary pool ports 9000-9005, so an
outgoing connection can never take a slot's port. A new slot's port is reserved before its first
start. Removing a slot releases only a port phpslot reserved; a slot port you had reserved
yourself stays reserved, also inside a range such as `9050-9150`.

The file holds the complete reserved list. Its `zz-` name sorts after every numbered file in
`/etc/sysctl.d`, `99-sysctl.conf` (`/etc/sysctl.conf`) included, so it is applied last at boot.
The next `phpslot add`, `upgrade`, `ext` change or `remove` replaces an older `99-centminmod-phpslots.conf`
with it. If you change
`ip_local_reserved_ports` in another sysctl file, apply that change (`sysctl -p <file>`) before
the next `phpslot add`, `upgrade`, `ext` change or `remove`, which rewrites this file from the running list. In
containers where `/proc/sys` is read-only, ports are not reserved.

**Library updates:** the PHP library version locks (`PHP_LIBS_VERSIONLOCK`) cover every slot.
A menu 5 build, or an unattended auto-update, updates those libraries for the primary PHP; slots
are not rebuilt with it, and a running slot keeps its loaded libraries until it restarts. If an
update leaves a slot unable to load a library, the next menu 5 or slot build names the slot and
the fix:

```
WARNING: PHP slot 74 cannot load libicuuc.so.73; rebuild it with: centmin-cli.sh phpslot upgrade 7.4.33
```

## Keeping End-of-Life Slots Patched

End-of-life PHP versions get no upstream fixes. When Centmin Mod publishes new backported
security patches for a PHP branch, rebuild the slot after `cmupdate` with the same
version, or a newer patch release:

```bash
cmupdate
./centmin-cli.sh phpslot upgrade 7.4.33
```

Running end-of-life PHP is a risk: keep slots for the sites that need them and move those sites
to a supported PHP when you can.

## Limitations

- **Extensions:** slots get the extensions listed in [PECL Extensions](#pecl-extensions). Other
  extensions menu 5 can build, such as the GeoIP and MaxMind DB (GeoIP2) extensions, are not
  built for slots.
- **Transport:** slots listen on TCP `127.0.0.1:90XY`; Unix sockets are not supported yet.
- **Features that cover only the primary PHP:**
  - centmin.sh menu 5 and auto-updates
  - centmin.sh menus 10, 13 and 15, which rebuild memcache/memcached, redis and imagick for
    the primary PHP only (use `phpslot upgrade` or `phpslot ext` for a slot)
  - the dmotd and cmsec PHP notices
  - the `fpmrestart` / `fpmstatus` shortcuts
  - `tools/phpfpm-brotli.sh`
- **Routes outside the switched files stay on the primary PHP:** the Akismet PHP location that
  `tools/autoprotect.sh` writes, a `wpsecure` file regenerated by `tools/regen_wpsecure.sh`, and
  `php-rediscache-shortttl.conf`. Switch the site again after regenerating its `wpsecure` file.
- **WP-CLI and PHP-FPM reloads outside the update script:** a plain `wp` command runs on the
  primary PHP. For a slot site, run WP-CLI as `/usr/local/php74/bin/php "$(command -v wp)" ...`.
  If `/etc/init.d/php-fpm` exists, the site's `wp_updater` script reloads the primary PHP-FPM
  through it instead of the slot's service.
- **WordPress template updates:** the automatic update of stock WordPress nginx includes (run by
  cpcheck when centmin.sh or centmin-cli.sh starts) skips sites switched to a slot, because their
  includes no longer match the stock files.
- **One build at a time:** slot builds take the PHP build lock exclusively. A menu 5 build started
  while a slot builds is refused with `another PHP build holds the source tree lock`, and the reverse;
  run it again when the other build has finished.

## Troubleshooting

| Message | Meaning |
|---------|---------|
| `PHP 7.3 does not build on this OS: the lowest slot branch here is 7.4` | The branch is below the OS minimum in the table above |
| `PHP 8.5 is the primary PHP version: upgrade it with centmin.sh menu 5` | A slot must use another branch |
| `PHP_EXTRAOPTS sets --includedir, which would install files outside the slot` | Remove directory options from `PHP_EXTRAOPTS` in custom_config.inc |
| `... has a customised fastcgi_pass, so it cannot be copied for a PHP slot` | `php.conf` is not a stock copy; restore its stock `fastcgi_pass` line |
| `... exists and was not made by phpslot: move it aside so phpslot can manage it` | A hand-made `php74.conf` (or `-wpsc`, `-rediscache`) is in the way |
| `nginx still loads a slot 74 include, or passes PHP to 127.0.0.1:9074, in these files` | Remove was stopped: those nginx files (wildcard includes too) still use the slot |
| `nginx -t failed: the example.com vhost files were restored` | The switch was undone; run `nginx -t` to see why |
| `nginx did not reload, so the example.com vhost files were restored` | The switch was undone; check `systemctl status nginx`, then switch again |
| `could not stop php74-fpm (state: ...)` | Remove was stopped after the archive was written and the service enabled again; check `systemctl status php74-fpm` |
| `PHP slot 74: the redis extension build failed` | Ending there: an upgrade or `ext add` stopped at an extension the slot must have, and the slot was put back; see the build output above it (see [PECL Extensions](#pecl-extensions)). Ending in "(see above)": a build from the settings carried on, and a later line says the slot is built without redis |
| `PHP slot 74: redis still loads from another file in ...` | `ext remove` was refused: a line in another ini file (or `php.ini`) loads it; remove that line first |
| `PHP slot 74: redis no longer loads without igbinary` | `ext remove igbinary` was refused because redis, which loaded before, was built with it: remove redis first |
| `memcache is not built for PHP 8.6 (no upstream support yet)` | memcache has no release for that PHP yet; a build from the settings goes on without it, `ext add memcache` is refused. The same goes for mcrypt and swoole on PHP 8.6 |
| `swoole is not built for PHP 7.4: the releases with the upload file deletion fix ... need PHP 8.1 or newer` | The swoole versions menu 5 uses for PHP 7.2 to 8.0 let a request delete files, and the fixed releases need PHP 8.1 or newer; use a PHP 8.1 or newer slot for swoole |
| `ionCube has no loader for PHP 8.6 yet` | ionCube publishes no loader for PHP 8.0 or 8.6; use a slot of a version it supports for ionCube-encoded code |
| `ionCube is not installed for PHP 8.5 yet: addons/ioncube.sh skips PHP 8.5 for the primary PHP too` | ionCube ships an 8.5 loader, but Centmin Mod's ionCube addon does not install it for 8.5 yet; use a PHP 8.1 to 8.4 slot for ionCube-encoded code |
| `PHP slot 74: swoole is not built for PHP 7.4 ...: take it out with: centmin-cli.sh phpslot ext 74 remove swoole` | phpslot does not build swoole for that PHP, but the slot has one: in its `EXTENSIONS=` list, or a `swoole.ini` (or parked `swoole.ini.missing-so`) you built yourself, which the message names. Run `phpslot ext 74 remove swoole` (no rebuild), then the command again. The slot was put back as it was |
| `PHP slot 74: cannot tell which libmcrypt-devel matches the installed libmcrypt` | rpm did not report one installed version of the library (an rpm database error, or two versions installed), so phpslot installs nothing for it: mcrypt is not built (or, when the message names `brotli-devel`, swoole builds without brotli; for `uw-imap-devel`, imap is not built). Check `rpm -q libmcrypt` (or `rpm -q brotli libc-client`) and run the command again |
| `/usr/local/php74/bin/php did not report its PHP_VERSION_ID: run this again` | The slot's `php` printed its version but then failed to run; `phpslot ext` changed nothing |
| `WARNING: PHP loads swoole 5.1.6, expected 6.1.13` | In a slot this fails the swoole build: another line in the slot's scan dir or `php.ini` loads a different swoole first. Remove that line, then run the command again |
| `Error: libmcrypt-config still not found after installation attempt.` | The libmcrypt packages could not be installed (for example the REMI or EPEL repository is unreachable); mcrypt is left out or the command fails as described in [PECL Extensions](#pecl-extensions) |
| `PHP slot 74: the ionCube loader download ioncube_loaders_lin_x86-64.tar.gz failed or is incomplete` | The ionCube download failed or was cut short; run the command again |
| `PHP slot 74: no ionCube loader for PHP 7.4 was copied to ...` | The ionCube download failed or did not hold a loader for that PHP; see the download output above it |
| `PHP slot 74: could not check that redis loads` | The slot's `php` failed to run (not just a missing extension): see the output after the message |
| `PHP slot 74: redis does not load now, before igbinary is removed` | A warning only: redis was already broken, and the removal goes on. Rebuild the slot with `phpslot upgrade` once the cause is fixed |
| `PHP slot 74: could not check that redis no longer loads` | The slot's `php` failed to run after the ini was removed; `ext remove` was undone |
| `redis is there but was not built by phpslot (there is no redis.ini): left as it is` | A build from the settings found a module you built yourself (in the extension dir, or loaded by another ini); it was not rebuilt or removed |
| `... in its EXTENSIONS list is not a PECL extension phpslot builds` | The `EXTENSIONS=` line in `/etc/centminmod/php-slots/74.conf` was edited; list only names that `phpslot ext 74` shows after "phpslot can build for PHP 7.4", separated by spaces |
| `PHP slot 74: redis was built but does not load` | The new `.so` cannot be loaded by the slot's PHP; the upgrade or `ext add` was undone |
| `PHP slot 74 is built without redis (see above)` | A build from the menu 5 settings left that extension out; try it again later with `phpslot ext 74 add redis` |
| `PHP slot 74: imagick was not built: see the reason above` | An upgrade or `phpslot ext` needed that extension and its installer built nothing, usually because a system library is missing; the slot was left as it was |
| `'apcu' is not a PECL extension phpslot can build` | Only the extensions listed by `phpslot ext 74` can be added |
| `... php74-fpm.service was not made by phpslot and php74-fpm is running` | Another program's service of that name runs; stop it before removing the slot |
| `... already defines php74-fpm` | A package or another program ships a service of that name; the slot cannot use it |
| `another phpslot command is running` | Wait for it to finish; menu 22 also takes this lock for its final switch |
| `an earlier upgrade or ext change of slot 74 stopped before its copy was put back` | Check the copy, then run the one restore command the message prints: it puts back the copies, the registry when its marker is complete, then restarts the slot |
| `... is a symlink: PHP slots need their own directories` or `... links outside /usr/local/php74` | `/usr/local/php74`, the scan dir, or a link inside the prefix points elsewhere; replace it with a real directory or file |
| `... is a symlink: copy the file into /etc/centminmod/php74.d instead` or `... is hard-linked to another file` | The slot's scan dir, `php.ini` or `php-fpm.conf` shares a file with another PHP; give the slot its own copy |
| `/etc/centminmod/php74.d already exists and was not made by phpslot` | `phpslot add` found a scan dir it did not create; move it aside first |
| `slot 74 already loads redis from another ini file` | `ext add redis` was refused: you built and load redis yourself; remove that line and its `.so` first, or keep it |
| `... is still there, with no copies` | A restore was cut short, or a marker could not be removed after a commit: the message prints the command for each case |
| `PHP_EXTRAOPTS turns OPcache off` | Remove `--disable-opcache` or `--enable-opcache=no` from `PHP_EXTRAOPTS`; `--disable-opcache-jit` is fine |
| `... php74-fpm.service or ... php74-fpm already exists and was not made by phpslot` | Another program owns that service or logrotate file; move it aside first |
| `127.0.0.1:9074 is not served by php74-fpm` | Another program listens on the slot port |
| `could not read the primary PHP version with php-config` | `/usr/local/bin/php-config` does not run; repair the primary PHP with menu 5 |
| `/usr/local/nginx/conf/php.conf is missing` | The slot nginx includes are copied from it; restore it |
| `slot 74 builds run only through centmin-cli.sh phpslot` | A `phpupgrade` was run with phpslot's internal settings; use `phpslot add`, `upgrade` or `ext` |

Checks:

```bash
systemctl status php74-fpm
journalctl -u php74-fpm --no-pager -n 30
tail /var/log/php74-fpm/www-error.log
/usr/local/php74/bin/php -v
```

## Related

- [Centmin Mod Getting Started Guide](https://centminmod.com/getstarted.html)
- [Centmin Mod community forum](https://community.centminmod.com/)
