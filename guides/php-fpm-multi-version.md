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
- A slot's branch must differ from the primary PHP's branch. To change the primary PHP, use menu 5.

| OS | Slot versions | Needs `--force` | Notes |
|----|---------------|-----------------|-------|
| EL8 (AlmaLinux/Rocky 8) | PHP 7.2 to 8.6 | 7.2, 7.3 | system OpenSSL 1.1.1 |
| EL9 (AlmaLinux/Rocky 9) | PHP 7.4 to 8.6 | none | 7.4/8.0 use Centmin Mod's OpenSSL 1.1.1 in `/opt/openssl` and curl in `/opt/curl_php` |
| EL10 (AlmaLinux/Rocky 10) | PHP 7.4 to 8.6 | 7.4 | 7.4/8.0 use `/opt/openssl`; PHP 7.4 uses EPEL `enchant-devel` 1.6 |

`--force` marks a branch that has no tested slot build on that OS yet. It builds the same way.
PHP 7.2 and 7.3 cannot build on EL9 or EL10, because they do not support OpenSSL 3.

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
changed by slot commands.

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
1. The request is checked first: the OS, the version, the primary PHP's branch and the port.
   A refused request changes no slot files.
2. The slot's files are prepared and the menu 5 build runs with the slot's prefix and ini scan
   dir. Before `make install`, the build checks that every install path is under
   `/usr/local/php74`.
3. The slot's service is written, started and checked: its own binary at that version must
   listen on its port. Only then is the service enabled and the slot recorded.

If the build fails, no service is written. If the new service does not start, it is removed again.
Either way the files stay in `/usr/local/php74` so you can look at them, and the same
`phpslot add` command can be rerun.

The slot build log is the normal PHP upgrade log in `/root/centminlogs/`.

### List slots

```
./centmin-cli.sh phpslot list
SLOT  VERSION    PORT   STATE      PREFIX
74    7.4.33     9074   active     /usr/local/php74
```

Slot files with no registry entry, for example after an interrupted add, show as `orphan`.

### Upgrade a slot

```bash
./centmin-cli.sh phpslot upgrade 7.4.33
```

This rebuilds the slot with the same source compile and restarts only `php74-fpm`. If the
rebuild fails, the running slot is left alone.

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

It stops and disables the service, then deletes the slot prefix, its scan dir, logs and nginx
includes. The slot's `php.ini`, scan dir and `php-fpm.conf` are archived first in
`/root/centminlogs/phpslot/php74-removed-<date>.tar.gz`.

## Switching a Site to a Slot

```bash
./centmin-cli.sh phpslot switch example.com 74
```

This changes the site's PHP include lines in `conf.d/example.com.conf`,
`conf.d/example.com.ssl.conf` and `wpincludes/example.com/*.conf` from `php.conf` to `php74.conf`.
The same applies to `php-wpsc.conf` and `php-rediscache.conf`, including commented alternatives.
For WordPress sites it also updates:

- the FastCGI cache include `wpincludes/example.com/php-fastcgicache.conf`, which gets the slot's
  address; its original `fastcgi_pass` line is stored and put back when you switch back
- `/root/tools/wp_updater_example.com.sh`, so its WP-CLI runs and PHP-FPM reloads use the slot

Then `nginx -t` runs. If the test fails, every changed file is restored and nothing is reloaded.
On success, nginx is reloaded. The files as they were before each switch are kept in
`/root/centminlogs/phpslot/switch-example.com-<date>.tar.gz`.

To go back:

```bash
./centmin-cli.sh phpslot switch example.com primary
```

Switching back restores the site's files byte for byte.

**FastCGI cache sites:** the cache key has no PHP version in it, so pages that are already
cached keep the previous PHP's output until they expire. Purge the site's cache after a switch
if you need the change at once. To check which PHP serves the site, request a page that is not
cached, for example with a query string.

**Non-WordPress vhosts** (menu 2, `nv`): create the vhost as usual, then switch it.

### The slot nginx includes

`phpXY.conf`, `phpXY-wpsc.conf` and `phpXY-rediscache.conf` are copies of `php.conf`,
`php-wpsc.conf` and `php-rediscache.conf` in which only the `fastcgi_pass` line changes to
`127.0.0.1:90XY`. Each starts with a `# generated by centmin-cli.sh phpslot` line. They are
regenerated by `phpslot sync`, and automatically when centmin.sh or centmin-cli.sh starts and
`php.conf` has changed.

The copy needs a stock `php.conf` with exactly one `fastcgi_pass` line, pointing at `dft_php`,
`127.0.0.1:9000` or a Unix socket. A customised `php.conf` is reported, not copied.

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
WP_PHPSLOT='74'        # or 'primary'
```

For a site on a slot, menu 22:
- runs its PHP preflight against the slot: the slot's include, port, CLI PHP and running php-fpm
  binary must all check out
- runs WP-CLI on the slot's PHP
- switches the vhost to the slot after it has been created

The slot choice applies to every cache mode; the Cache Enabler and FastCGI cache modes have been
tested end to end.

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

- When a build has to rebuild it, a copy of the previous build is kept, and it is put back if the
  rebuild fails or is interrupted.
- An OpenSSL build into `/opt/openssl` that is not 1.1.1 stops while any PHP still links its
  libraries.

## Ports and Library Updates

**Ports:** slot ports are added to `net.ipv4.ip_local_reserved_ports` in
`/etc/sysctl.d/99-centminmod-phpslots.conf`, together with the primary pool ports 9000-9005, so an
outgoing connection can never take a slot's port.

**Library updates:** the PHP library version locks (`PHP_LIBS_VERSIONLOCK`) cover every slot.
If a library update still leaves a slot unable to load a library, the next menu 5 or slot build
names the slot and the fix:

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
- **One build at a time:** slot builds take the PHP build lock exclusively. A menu 5 build started
  while a slot builds is refused with `another PHP build holds the source tree lock`, and the reverse;
  run it again when the other build has finished.

## Troubleshooting

| Message | Meaning |
|---------|---------|
| `PHP 7.3 does not build on this OS: the lowest slot branch here is 7.4` | The branch is below the OS minimum in the table above |
| `PHP 7.4 slots are not build-tested on this OS yet; rerun with --force to build it anyway` | Add `--force` to build it anyway |
| `PHP 8.5 is the primary PHP version: upgrade it with centmin.sh menu 5` | A slot must use another branch |
| `PHP_EXTRAOPTS sets --includedir, which would install files outside the slot` | Remove directory options from `PHP_EXTRAOPTS` in custom_config.inc |
| `... has a customised fastcgi_pass, so it cannot be copied for a PHP slot` | `php.conf` is not a stock copy; restore the stock line or create the slot include yourself |
| `nginx -t failed: the example.com vhost files were restored` | The switch was undone; run `nginx -t` to see why |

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
