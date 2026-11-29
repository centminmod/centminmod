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

**What a slot gets:** every PHP extension that is compiled in by the menu 5 build (mysqli,
pdo_mysql, curl, gd, intl, mbstring, sodium, zip, xsl and the rest) plus Zend OPcache. Centmin
Mod's backported PHP security patches for end-of-life PHP versions are applied the same way as in
menu 5.

**What a slot does not get yet:** PECL and addon extensions such as redis, igbinary, imagick,
memcached, mongodb, swoole, mcrypt or ionCube. A slot does not run on a Unix socket either. See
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
| PHP-FPM config | `/usr/local/php74/etc/php-fpm.conf` (pool `[www74]`, kept on upgrades) |
| Service | `php74-fpm.service`, listening on `127.0.0.1:9074` |
| Status / ping | `/phpstatus74`, `/phpping74` |
| Logs | `/var/log/php74-fpm/` and `/etc/logrotate.d/php74-fpm` |
| Registry | `/etc/centminmod/php-slots/74.conf` |
| nginx includes | `/usr/local/nginx/conf/php74.conf`, `php74-wpsc.conf`, `php74-rediscache.conf` |

The primary PHP's files, `/etc/centminmod/php.d`, `php-fpm.service` and port 9000 are never
changed by slot commands. Like every `centmin-cli.sh` command, `phpslot` first runs Centmin Mod's
usual startup checks.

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

This rebuilds the slot with the same source compile and restarts only `php74-fpm`. The current
build is copied aside first, to `/usr/local/php74.phpslot-prev` and
`/etc/centminmod/php74.d.phpslot-prev`, so the upgrade needs that much free disk space. If the
build fails, is interrupted, or the new build does not start, the previous build is put back and
the slot runs on it again. An interrupt after the new build is running and recorded keeps the new
build.

If an earlier upgrade stopped before its copy was put back (for example, the server lost power),
the next upgrade is refused and prints a restore command for each copy that is left. Check the
copy first. Copies are only dropped by themselves when the live slot runs the version its registry
records.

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

The slot's `php.ini`, scan dir, `php-fpm.conf`, service file and any service drop-in directory
are then archived in `/root/centminlogs/phpslot/php74-removed-<date>.tar.gz`. If the archive
cannot be written or read back, nothing is removed. Otherwise phpslot stops and disables the
service; if it does not stop, it is enabled again and nothing else is removed. Then it deletes
the registry entry, the slot prefix, its scan dir, logs and nginx includes. A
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
The next `phpslot add`, `upgrade` or `remove` replaces an older `99-centminmod-phpslots.conf`
with it. If you change
`ip_local_reserved_ports` in another sysctl file, apply that change (`sysctl -p <file>`) before
the next `phpslot add`, `upgrade` or `remove`, which rewrites this file from the running list. In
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

- **Extensions:** PECL and addon extensions (redis, igbinary, imagick, memcached, mongodb,
  swoole, mcrypt, ionCube) are not built for slots yet.
- **Transport:** slots listen on TCP `127.0.0.1:90XY`; Unix sockets are not supported yet.
- **Features that cover only the primary PHP:**
  - centmin.sh menu 5 and auto-updates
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
| `... php74-fpm.service was not made by phpslot and php74-fpm is running` | Another program's service of that name runs; stop it before removing the slot |
| `... already defines php74-fpm` | A package or another program ships a service of that name; the slot cannot use it |
| `another phpslot command is running` | Wait for it to finish; menu 22 also takes this lock for its final switch |
| `an earlier upgrade of slot 74 stopped before its copy was put back` | Check the copy, then run the restore commands the message prints |
| `PHP_EXTRAOPTS turns OPcache off` | Remove `--disable-opcache` or `--enable-opcache=no` from `PHP_EXTRAOPTS`; `--disable-opcache-jit` is fine |
| `... php74-fpm.service or ... php74-fpm already exists and was not made by phpslot` | Another program owns that service or logrotate file; move it aside first |
| `127.0.0.1:9074 is not served by php74-fpm` | Another program listens on the slot port |
| `could not read the primary PHP version with php-config` | `/usr/local/bin/php-config` does not run; repair the primary PHP with menu 5 |
| `/usr/local/nginx/conf/php.conf is missing` | The slot nginx includes are copied from it; restore it |
| `slot 74 builds run only through centmin-cli.sh phpslot` | A `phpupgrade` was run with phpslot's internal settings; use `phpslot add` or `upgrade` |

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
