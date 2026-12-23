# Whole-Server Backup and Server Consolidation

Back up a whole Centmin Mod server so it can be restored in one step, and move the sites from several Centmin Mod servers onto one.

This guide uses the `centmin.sh` menu 21 tools in 141.00beta01. The full reference for those tools is [centmin.sh menu 21: migration and backup storage](../datamanagement/centmin.sh-menu-21.readme.md).

## Which method do I need?

| Goal | Method |
| --- | --- |
| Get the same server back exactly as it was, in one restore | Whole-server image, plus a menu 21 database backup taken just before it |
| Recover one site, one database or one config file | Menu 21 backups |
| Move one server to a new server or a newer OS | Fresh Centmin Mod install, then menu 21 transfer and restore |
| Merge several servers into one | Fresh Centmin Mod install, then one site at a time with menu 21 native SQL backups |

An image and menu 21 backups solve different problems, so keep both. An image is quick to restore but is all or nothing. Menu 21 backups restore single parts, and work across OS and MariaDB versions when you use native SQL.

## Part 1: Whole-server image

Menu 21 does not make a bootable image. Use one of these:

- your provider's snapshot or image feature, for a VPS or cloud server
- a disk imaging or bare-metal recovery tool, for a dedicated server

### Before each image

A live image can catch MariaDB partway through a write. Take a consistent database copy first, so the image always holds one you can restore:

```bash
cd /usr/local/src/centminmod/datamanagement
./backups.sh backup-mariabackup
```

This needs the `psmisc` package and the `MariaDB-backup` package that matches your MariaDB version. `./backups.sh backup-mysql` needs neither. It saves the databases as native SQL, which takes longer to restore.

A successful run prints a `BACKUP_RESULT` line with the backup directory. Check that the directory has a `COMPLETE` file and no `INCOMPLETE` file.

If a short outage is fine, stopping MariaDB while the snapshot is taken is the simplest way to get clean database files:

```bash
systemctl stop mariadb
# take the snapshot now
systemctl start mariadb
```

### Keep a copy somewhere else

A snapshot stored with the same provider is lost if you lose the account. Also send the menu 21 backups to S3-compatible storage such as Amazon S3 or Cloudflare R2: menu 21 option 2 sets up the credentials profile and option 9 uploads a directory.

### Restoring to different hardware or a new IP

| Check | Why |
| --- | --- |
| Network configuration | The image has the old server's IP address and interface names |
| `listen` lines in `/usr/local/nginx/conf/conf.d/` | A vhost bound to the old IP stops nginx from starting |
| CSF (`/etc/csf/csf.conf`, `csf.allow`) | Interface names and allowed IPs may have changed |
| Nginx and PHP binaries | Centmin Mod can compile them for the exact CPU (`MARCH_TARGETNATIVE='y'`). On an older or different CPU they can crash with `Illegal instruction`. Rebuild with menu 4 and menu 5 |
| `/etc/machine-id` | Menu 21 names backups by machine ID. If the old server keeps running, the two servers need different IDs |
| DNS and SSL certificates | Existing certificates keep working. Renewals that validate over HTTP need DNS to point to the new server |

Then test before moving traffic:

```bash
nginx -t
php-fpm -t
systemctl --failed
curl -I --resolve example.com:443:NEW_SERVER_IP https://example.com/
```

An image you have never restored is not yet a backup. Restore one to a spare server and check a login, an upload and a database write.

## Part 2: Merge several servers into one

Menu 21 can do this, but not in one step. It copies each server's backup to the new server and leaves it there for review. You then add the sites one at a time.

**Use native SQL backups, not physical ones.** A physical MariaDB restore replaces the whole database server, so restoring a second server's backup would remove the first server's databases. Native SQL restores one database at a time.

### 1. Prepare the new server

1. Install Centmin Mod, with a MariaDB version the same as or newer than every source server.
2. Check that the PHP version suits all the sites.
3. Check that `lower_case_table_names` matches the source servers. The restore refuses a mismatch.
4. Turn off the MariaDB event scheduler until you finish. The restore refuses to run while it is on.

### 2. Look for name clashes

List the sites, databases and database users on each source server:

```bash
ls /home/nginx/domains
mysql -NBe 'SHOW DATABASES'
mysql -NBe 'SELECT user, host FROM mysql.user'
```

The same database name on two servers has to be sorted out before you start. The restore stops if the database already exists; it never overwrites or renames one. Two sites can't share a database user name either, unless they also share its password.

### 3. Back up and transfer each source server

**Source servers on 140.00beta01 or 132.00stable:** their menu 21 scripts are older. The old `tunnel-transfers.sh` has no `ssh` method: it ignores `-m ssh` and sends the data unencrypted. Copy the scripts from the new server to the source server, and run the commands below from that copy:

```bash
scp -r /usr/local/src/centminmod/datamanagement root@SOURCE_SERVER_IP:/root/datamanagement-141
```

On every source server, create an SSH key for the new server. This asks for the new server's root password once, and also saves its host key, which the transfer needs. Menu 21 option 1 does the same:

```bash
cd /usr/local/src/centminmod/datamanagement
./keygen.sh gen ed25519 NEW_SERVER_IP 22 root backup-key '' backup
```

It ends with `Key enrolled and verified:` and the key path, normally `/root/.ssh/backup.key`. If the new server's SSH port is not 22, change it here and add `-p PORT` to the transfer commands below.

Then back up. The first command saves files and configuration, the second saves the databases as native SQL:

```bash
./backups.sh backup-files
./backups.sh backup-mysql
```

Transfer both backup directories, using the paths from the two `BACKUP_RESULT` lines:

```bash
./tunnel-transfers.sh -h NEW_SERVER_IP -s /home/databackup/SOURCE_ID/FILES_RUN_ID \
  -r /home/remotebackup -k /root/.ssh/backup.key -m ssh
./tunnel-transfers.sh -h NEW_SERVER_IP -s /home/mysqlbackup/SOURCE_ID/SQL_RUN_ID \
  -r /home/remotebackup -k /root/.ssh/backup.key -m ssh
```

`-m ssh` encrypts the data. The faster `nc` and `socat` methods do not, so use those only over a private network. `NEW_SERVER_IP` must be an IPv4 address.

Each transfer prints a `TRANSFER_RESULT` line with its own new directory on the new server. No `TRANSFER_RESULT` line means the transfer failed. Each server's backups arrive under their own `SOURCE_ID`, so they can't overwrite each other.

### 4. Add the sites one at a time

On the new server, set these to the two `TRANSFER_RESULT` directories of the source server you are working on:

```bash
FILES_DIR=/home/remotebackup/SOURCE_ID/FILES_TRANSFER
SQL_DIR=/home/remotebackup/SOURCE_ID/SQL_TRANSFER
```

`$FILES_DIR` holds a `files` directory. If it holds `centminmod_backup.tar.zst` instead, because S3 upload or archives are turned on in `backups.ini`, [extract the archive](../datamanagement/centmin.sh-menu-21.readme.md#restore-files) first.

For each site:

1. Create the site with menu 2, WordPress sites too. Menu 22 would install a new WordPress with its own database, user and update job, which you would then have to remove.
2. Restore its database:

   ```bash
   MY_CNF=/root/.my.cnf bash "$SQL_DIR/mysql/restore.sh" --database my_database
   ```

   If its views or routines use another database, restore that one first. If a restore fails partway, drop the partly restored database before you try again.

3. Create its database user. `accounts-review.sql` in `$SQL_DIR/mysql` lists the old users and privileges when the source server's MariaDB tools support it. Copy only the lines this site needs.
4. Copy its files from the backup and set the owner:

   ```bash
   rsync -a "$FILES_DIR/files/home/nginx/domains/example.com/public/" \
     /home/nginx/domains/example.com/public/
   chown -R nginx:nginx /home/nginx/domains/example.com/public
   ```

5. Compare the old vhost file in `$FILES_DIR/files/usr/local/nginx/conf/conf.d/` with the new one, and carry over custom rules by hand. A WordPress site made with menu 22 also has include files in `$FILES_DIR/files/usr/local/nginx/conf/wpincludes/example.com/`. Copy that directory together with the lines that include it. Run `nginx -t` before you restart nginx.
6. Note the site's cron jobs and the scripts they run, such as `/root/tools/wp_updater_example.com.sh`. Leave the jobs off on the new server until you switch over.
7. Test it with the `curl --resolve` command above, before you change DNS.

Don't copy a whole `/etc`, `/root` or nginx `conf` directory from a source server. The last one copied would overwrite the settings of the others.

### 5. Switch over

The copies from step 4 are now out of date, so take both backups again:

1. Stop writes on the old site, for example with maintenance mode, and stop its cron jobs.
2. On the old server, run both backup commands and both transfers from step 3 again. Go on only if all four succeed.
3. On the new server, set `FILES_DIR` and `SQL_DIR` to the two new `TRANSFER_RESULT` directories.
4. Drop the test copy of the database on the new server, then restore the new one with the command from step 4.
5. Run the `rsync` and `chown` commands from step 4 again. They now copy the uploads made since the first backup. Files deleted on the old site since then stay on the new one, unless you add `--delete`, which also removes files that exist only on the new server.
6. Test the site with `curl --resolve` again, including a login and an upload.
7. Change DNS, set up or renew the SSL certificate, then turn on the site's cron jobs on the new server.
8. Keep the old server unchanged until the site has run normally for a while. Once the new server accepts writes, going back means copying the new data back too.

### 6. Size the new server for the total

Add up what the old servers used: PHP-FPM `pm.max_children`, MariaDB `innodb_buffer_pool_size` and `max_connections`, Redis or Memcached memory, and disk space for the sites plus the staged backups.

Redis, KeyDB, PostgreSQL and Elasticsearch data are not in menu 21 backups. Move those with their own backup tools.

## Related guides

- [SSL Certificate Multi-Server Setup](ssl-letsencrypt-multi-server.md)
- [centmin.sh menu 21: migration and backup storage](../datamanagement/centmin.sh-menu-21.readme.md)
