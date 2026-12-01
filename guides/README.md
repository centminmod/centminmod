# Centmin Mod User Guides

Practical guides for common Centmin Mod configurations and workflows.

---

## Quick Navigation

| Guide | Category | Created | Updated |
|-------|----------|---------|---------|
| [SSL Certificate Multi-Server Setup](ssl-letsencrypt-multi-server.md) | SSL & HTTPS | 2026-01-31 | 2026-01-31 |
| [Nginx Docker Reverse Proxy](nginx-docker-reverse-proxy.md) | Nginx & Docker | 2026-01-31 | 2026-01-31 |
| [Nginx Modules in 141.00beta01](nginx-141-modules.md) | Nginx | 2026-11-09 | 2026-11-09 |
| [AI Crawler Maps for Nginx](nginx-ai-crawlers.md) | Nginx & Bots | 2026-11-09 | 2026-11-09 |
| [Anubis Bot Challenge for Nginx](nginx-anubis.md) | Nginx & Bots | 2026-11-09 | 2026-11-18 |
| [MCP / SSE / LLM Reverse Proxy](nginx-mcp-proxy.md) | Nginx & AI | 2026-11-09 | 2026-11-09 |
| [XenForo Guest Page Cache](xenforo-guest-page-cache.md) | Nginx & XenForo | 2026-11-19 | 2026-11-19 |
| [Multiple PHP-FPM Versions (PHP-FPM Slots)](php-fpm-multi-version.md) | PHP | 2026-11-29 | 2026-12-01 |
| [fail2ban for Nginx with nftables Bans](fail2ban-nginx.md) | Security & Nginx | 2026-11-30 | 2026-12-01 |

---

## Guide Details

### SSL Certificate Multi-Server Setup

**File:** [ssl-letsencrypt-multi-server.md](ssl-letsencrypt-multi-server.md)

Run the same domain with valid Let's Encrypt SSL certificates on multiple Centmin Mod servers.

**Use cases covered:**
- Server migration (move site from old server to new server)
- Load balancing / high availability (multiple servers, same domain)
- Staging/testing (test on new server before DNS switch)
- Disaster recovery (backup server ready to take over)

**Topics include:**
- Decision tree for choosing the right certificate method
- Cloudflare DNS API validation setup for multi-server environments
- Certificate transfer between servers
- Using `reissue-only` vs `issue` commands
- Staging workflow with hosts file testing
- Troubleshooting certificate validation failures

---

### Nginx Docker Reverse Proxy

**File:** [nginx-docker-reverse-proxy.md](nginx-docker-reverse-proxy.md)

Configure Centmin Mod nginx as a reverse proxy for Docker containers.

**Use cases covered:**
- Running Docker applications (Fider, Grafana, Mattermost, etc.) behind nginx
- SSL/TLS termination for containerized apps
- WebSocket support for real-time applications
- CSF firewall integration with Docker

**Topics include:**
- Docker network architecture and port mapping best practices
- Essential proxy headers configuration
- WebSocket support setup
- Step-by-step Fider application example
- CSF firewall configuration for Docker (docker.sh csf-setup)
- Generic nginx reverse proxy templates
- Common Docker applications configuration (Node.js, Django, Grafana, Mattermost)
- Troubleshooting 502/504 errors, connection issues, and SSL problems

---

### Nginx Modules in 141.00beta01

**File:** [nginx-141-modules.md](nginx-141-modules.md)

What changed for nginx modules in Centmin Mod 141.00beta01, and how to turn on the new optional modules.

**Use cases covered:**
- Picking up the module security updates (njs, ngx_cache_purge, Angie, freenginx, ModSecurity)
- Running JavaScript on the QuickJS engine with njs
- JWT authentication, key-value lookups and Redis-backed rate limiting in nginx
- Prometheus metrics, JA4 fingerprints and other Lua libraries
- OpenTelemetry tracing and HTTP-FLV live streaming

**Topics include:**
- Turning optional modules on and off with custom_config.inc and a menu 4 rebuild
- Checking a build with nginx -V and dynamic-modules.conf
- The JSON module and Angie ACME client, both on by default
- Example configs for each optional module
- Moving off the deprecated sticky and JA3 modules
- Upgrade notes for existing servers

---

### AI Crawler Maps for Nginx

**File:** [nginx-ai-crawlers.md](nginx-ai-crawlers.md)

Sort AI crawlers by what they do, then rate limit or block each kind separately with tools/nginx-aicrawlers.sh and botlimit.conf.

**Use cases covered:**
- Blocking AI training crawlers while allowing AI search and user-requested fetches
- Catching fake Googlebot and bingbot traffic from IPs outside their published ranges
- Keeping crawler IP lists current with a daily update

**Topics include:**
- Updating an older botlimit.conf
- dry-run, update, status and cron-install
- Per-category levels and vhost rate limit and block lines
- Settings and troubleshooting false matches and proxies

---

### Anubis Bot Challenge for Nginx

**File:** [nginx-anubis.md](nginx-anubis.md)

Protect a site from scrapers with an Anubis proof-of-work challenge, using addons/anubis.sh and nginx auth_request.

**Use cases covered:**
- Stopping scrapers that pretend to be browsers
- Protecting a whole site or chosen paths
- Exempting APIs, feeds and webhooks
- Running Anubis on a site behind Cloudflare

**Topics include:**
- Building nginx with auth_request
- Installing, checking status and uninstalling Anubis
- Adding the includes to a vhost, and what each page costs in checks
- What the default bot policy allows, challenges and denies
- Editing the bot policy and settings, including redirect domains and optional Go memory tuning
- Benchmarking a site that runs Anubis
- Troubleshooting 500 errors, challenge loops, Cloudflare and redirect errors, and location conflicts

---

### MCP / SSE / LLM Reverse Proxy

**File:** [nginx-mcp-proxy.md](nginx-mcp-proxy.md)

Put an MCP server, an SSE stream or a streaming LLM API behind nginx with the mcp_proxy.conf templates.

**Use cases covered:**
- Hosting a remote MCP server behind nginx with HTTPS
- Streaming LLM API responses without buffering
- Session affinity and load balancing for MCP and LLM backends

**Topics include:**
- The Origin allow list the MCP specification requires
- Upstream and location setup, and testing with curl
- Changing template settings safely
- Optional Mcp-Method and Mcp-Name header checks with the nginx JSON module
- Troubleshooting buffering, timeouts, 403 and 400 responses

---

### XenForo Guest Page Cache

**File:** [xenforo-guest-page-cache.md](xenforo-guest-page-cache.md)

Serve XenForo 2.3 pages to guests from a cache, with nginx's FastCGI cache or XenForo's own page cache.

**Use cases covered:**
- Keeping PHP-FPM free during floods of guest traffic
- Caching guest pages without serving them to logged-in members
- Choosing between nginx's cache (fastest) and XenForo's (per-visitor CSRF token)

**Topics include:**
- Measured requests/s for no cache, XenForo's page cache and the nginx cache
- Cache path, cookie and URL bypass maps, and the per-site include
- Checking HIT and BYPASS with curl, clearing and removing the cache
- XenForo's page cache with its own Redis context
- The shared CSRF token trade-off, and pitfalls such as turning off XenForo's gzip

---

### Multiple PHP-FPM Versions (PHP-FPM Slots)

**File:** [php-fpm-multi-version.md](php-fpm-multi-version.md)

Run extra PHP versions beside the main PHP, built by the same source compile as centmin.sh menu 5, and choose the PHP per site.

**Use cases covered:**
- An end-of-life PHP 7.4 or 8.0 for an older application next to PHP 8.5 for everything else
- Testing a site on a newer PHP before upgrading the main PHP
- New WordPress sites on a chosen PHP version through centmin.sh menu 22

**Topics include:**
- Supported PHP 7.2 to 8.6 versions per OS (EL8, EL9, EL10)
- `centmin-cli.sh phpslot` add, upgrade, list, switch, sync, ext and remove
- PECL and addon extensions in a slot (igbinary, redis, memcache, memcached, imagick, mailparse, timezonedb, mcrypt, mongodb, swoole, zopfli, brotli, lz4, lzf, zstd, ionCube)
- Switching a vhost or WordPress site to a slot and back
- Menu 22 slot choice and `WP_PHPSLOT`
- Per-slot php.ini settings, OpenSSL and curl for PHP 7.4/8.0, reserved ports and library locks
- Keeping end-of-life slots patched, limitations and troubleshooting

---

### fail2ban for Nginx with nftables Bans

**File:** [fail2ban-nginx.md](fail2ban-nginx.md)

Install and manage fail2ban with one setting (`FAIL2BAN_INSTALL='y'`). It bans IPs that nginx `limit_req` keeps rejecting, using nftables bans that work alongside CSF and survive `csf -r`.

**Use cases covered:**
- Banning bots that hammer WordPress `wp-login.php` and `xmlrpc.php` on Centmin Mod WordPress sites
- Rate-limit bans for your own `limit_req` locations
- Servers behind Cloudflare that need real visitor IPs in nginx logs
- Moving from the older centminmod-fail2ban source install

**Topics include:**
- `tools/fail2ban.sh` install, ensure, status, uninstall, `realip on|off|check` and `migrate --check`
- The managed jail settings, ban lengths and the ignore list (`FAIL2BAN_IGNOREIP`)
- Why the nginx-http-auth jail is left off
- Cloudflare real IP include, what a local ban does and does not stop for proxied sites
- CSF, firewalld and why nftables.service must stay disabled
- Checking, unbanning, overrides and troubleshooting
