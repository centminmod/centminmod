#!/usr/bin/env python3
"""Optional developer checks requiring Python 3.6+; run test-wordpress-config.sh.

Checks templates and PHP preflight without installing or changing a site.
Centmin Mod installation and auto-updates never invoke this test suite.
"""
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import zipfile

if not __debug__:
    sys.exit("WordPress tests require assertions; run test-wordpress-config.sh without Python -O.")

ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
GENERATORS = (
    "inc/wpsetup.inc",
    "inc/wpsetup-fastcgi-cache.inc",
    "tools/regen_wpsecure.sh",
    "tools/nvwp.sh",
    "tools/wp-cache-enabler-generate.sh",
)
ENV = {"PATH": os.environ["PATH"], "LC_ALL": "C"}


def shell(code, **env):
    return subprocess.run(["bash"], input=code, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          env={**ENV, **env})


def heredoc(source, filename, tag):
    match = re.search(r"^cat > [^\n]*" + re.escape(filename) + r"[^\n]*<<" + tag
                      + r"\n(.*?)\n" + tag + r"(?:\n|$)", source, re.M | re.S)
    assert match, filename
    return match[1] + "\n"


def shell_function(source, name):
    # a top-level Bash function, from its name at column 0 to the first "}" at column 0
    return re.search(r"^" + re.escape(name) + r"\(\) \{\n.*?^\}\n", source, re.M | re.S).group(0)


def render(body, prefix="", **variables):
    # Expand the actual template with Bash, but never execute an installer or
    # allow template command substitution to affect the host running this test.
    assert "$(" not in body and "`" not in body
    result = shell("cat <<CMM_TEST_EOF\n" + body + "CMM_TEST_EOF\n",
                   **{"WPSUBDIR": prefix, "vhostname": "wp-test.invalid",
                      "fastcgicache_name": "wptest", **variables})
    assert result.returncode == 0, result.stderr
    return result.stdout


def check_templates():
    sources = {name: (ROOT / name).read_text(encoding="utf-8") for name in GENERATORS}
    for name in (*GENERATORS, "inc/cpcheck.inc"):
        subprocess.run(["bash", "-n", str(ROOT / name)], check=True)
    for prefix in ("", "/blog", "/sites/news"):
        blocks = []
        for name, source in sources.items():
            output = render(heredoc(source, "wpsecure_", "EEF"), prefix)
            block = re.search(r"# WordPress OAuth discovery start\n.*?"
                              r"# WordPress OAuth discovery end\n", output, re.S).group()
            blocks.append(block)
            assert block.count("location = " + prefix + "/.well-known/oauth-") == 2, name
            assert block.count("try_files $uri " + prefix + "/index.php?$args;") == 2, name
            assert block.count("include /usr/local/nginx/conf/503include-only.conf;") == 2, name
            assert output.count("location ~ /.well-known/acme-challenge/(.*) {") == 1, name
            assert "${WPSUBDIR}" not in output and "\\$uri" not in output, name
        assert len(set(blocks)) == 1, "Generators disagree about discovery routing"

    source = sources["inc/wpsetup-fastcgi-cache.inc"]
    cache_map = render(heredoc(source, "wpfastcgi_cache_map.conf", "FCD"))
    rest = re.search(r"^\s+~(\S*wp-json\S*)\s+1;", cache_map, re.M).group(1)
    oauth = re.search(r"^\s+~(\S*oauth-\S*)\s+1;", cache_map, re.M).group(1)
    for prefix in ("", "/blog", "/sites/news"):
        for suffix in ("", "/", "?context=edit", "/wp/v2/users/me"):
            assert re.search(rest, prefix + "/wp-json" + suffix)
        for endpoint in ("protected-resource", "authorization-server"):
            for suffix in ("", "?test=1"):
                assert re.search(oauth, prefix + "/.well-known/oauth-" + endpoint + suffix)
    for uri in ("/wp-json-other", "/public-page", "/?redirect=/wp-json/"):
        assert not re.search(rest, uri), uri
    for uri in ("/.well-known/acme-challenge/token", "/.well-known/oauth-protected-resource-extra",
                "/public-page", "/x?url=/.well-known/oauth-protected-resource"):
        assert not re.search(oauth, uri), uri

    php = render(heredoc(source, "php-fastcgicache.conf", "HFF"))
    assert 'fastcgi_cache_key       "$scheme$request_method$host$request_uri$normalized_encoding";' in php
    for directive in ("fastcgi_no_cache", "fastcgi_cache_bypass"):
        line = re.search(r"^" + directive + r"\s+([^;]+);", php, re.M).group(1)
        assert "$http_authorization" in line.split(), directive
        assert "$wpfcgi_nocacheuri" in line.split(), directive
    for name in GENERATORS[:2]:
        redis = render(heredoc(sources[name], "rediscache_", "XFF"))
        assert 'if ($request_uri ~ "' + oauth + '") {\n  set $skip_cache 1;\n}' in redis, name
        # Redis EXPIRE takes whole seconds: a duration such as 6h fails and leaves the key with no TTL
        expires = re.findall(r"^\s*redis2_query expire \$key (\S+);", redis, re.M)
        assert expires == ["21600", "3600"], (name, expires)
        for filename, tag in (("php-rediscache.conf", "HFF"), ("php-rediscache-shortttl.conf", "HFI")):
            php = render(heredoc(sources[name], filename, tag))
            assert "srcache_fetch_skip $skip_cache;" in php and "srcache_store_skip $skip_cache;" in php
    assert "-subdir" not in sources["tools/regen_wpsecure.sh"]
    assert 'WPSUBDIR=""' in sources["tools/nvwp.sh"]
    assert 'WPSUBDIR=""' in sources["tools/wp-cache-enabler-generate.sh"]
    print("PASS: Bash syntax, five rendered generators, nested REST/discovery exclusions, cache gates and Redis TTLs")


def executable(path, body):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("#!/bin/bash\n" + body + "\n", encoding="utf-8")
    path.chmod(0o755)


def check_launcher():
    launcher = ROOT / "tools/test-wordpress-config.sh"
    bash, dirname = shutil.which("bash"), shutil.which("dirname")
    subprocess.run([bash, "-n", str(launcher)], check=True)
    cases = (
        ("missing Python", {}, 77, None),
        ("only old Python", {"python": False, "python3": False}, 77, None),
        ("python36 fallback", {"python3": False, "python36": True}, 0, "python36"),
        ("versioned fallback", {"python3": False, "python3.6": True}, 0, "python3.6"),
        ("venv Python", {"python": True}, 0, "python"),
        ("first compatible Python", {"python3": True, "python36": True}, 0, "python3"),
        ("test failure", {"python3": True}, 42, "python3"),
    )
    for label, interpreters, status, selected in cases:
        with tempfile.TemporaryDirectory(prefix="cmm-wp-launcher-") as directory:
            base = Path(directory)
            (base / "dirname").symlink_to(dirname)
            for name, compatible in interpreters.items():
                executable(base / name, 'if [[ "$2" = -c ]]; then exit ' + ("0" if compatible else "1")
                           + '; fi\nprintf "%s\\n" "${0##*/}" "$@" > "$TEST_ARGUMENTS"\nexit "$TEST_STATUS"')
            arguments = base / "arguments"
            result = subprocess.run([bash, str(launcher), "/repo with spaces"], encoding="utf-8",
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    env={"PATH": str(base), "TEST_ARGUMENTS": str(arguments),
                                         "TEST_STATUS": str(status), "PYTHONOPTIMIZE": "1"})
            assert result.returncode == status, (label, result.stdout, result.stderr)
            assert result.stdout == "", (label, result.stdout)
            if selected:
                assert result.stderr == "", (label, result.stderr)
                assert arguments.read_text(encoding="utf-8").splitlines() == [selected, "-E", str(launcher.with_suffix(".py")), "/repo with spaces"], label
            else:
                assert result.stderr.startswith("SKIP:") and not arguments.exists(), label
    print("PASS: optional test launcher skips unavailable Python, selects fallbacks and preserves test failures")


def check_php_preflight():
    source = (ROOT / "inc/wpsetup.inc").read_text(encoding="utf-8")
    helper = source.split("wpinstall() {", 1)[0]
    assert "wp_php_preflight || return 1" in source
    assert "wp_php_preflight || return 1" in (ROOT / "inc/wpsetup-fastcgi-cache.inc").read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="cmm-wp-php-") as directory:
        base = Path(directory)
        conf = base / "nginx"
        conf.mkdir()
        executable(base / "bin/php", 'printf "%s" "$CLI_VERSION"; exit "${CLI_STATUS:-0}"')
        executable(base / "bin/ss", 'printf "%s\\n" "$SS_OUTPUT"')
        executable(base / "bin/nginx", 'printf "%s\\n" "$NGINX_DUMP"; exit "${NGINX_STATUS:-0}"')
        executable(base / "bin/readlink", 'printf "%s\\n" "$FPM_EXE_TARGET"; exit "${READLINK_STATUS:-0}"')
        executable(base / "proc/4242/exe", 'printf "%s\\n" "$FPM_VERSION"; exit "${FPM_STATUS:-0}"')
        helper = helper.replace("/usr/local/nginx/conf/", str(conf) + "/").replace("/proc/", str(base / "proc") + "/")
        defaults = {
            "PATH": str(base / "bin") + os.pathsep + ENV["PATH"],
            "SCRIPT_DIR": str(ROOT),
            "NGINX_DUMP": "# configuration file " + str(conf / "default_phpupstream.conf") + ":",
            "CLI_VERSION": "80423", "FPM_VERSION": "PHP 8.4.23 (fpm-fcgi) (built: test)",
            "FPM_EXE_TARGET": "/usr/local/sbin/php-fpm",
            "SS_OUTPUT": 'LISTEN 0 128 127.0.0.1:9000 0.0.0.0:* users:(("php-fpm",pid=4242,fd=8))',
        }
        cases = (
            ("current CLI and FPM", True, {}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("legacy ss process tuple", True, {"SS_OUTPUT": 'LISTEN 0 128 127.0.0.1:9000 *:* users:(("php-fpm",4242,8))'}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("legacy ss wrong executable", False, {"SS_OUTPUT": 'LISTEN 0 128 127.0.0.1:9000 *:* users:(("php-fpm",4242,8))', "FPM_EXE_TARGET": "/usr/bin/custom-server"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("legacy ss invalid PID", False, {"SS_OUTPUT": 'LISTEN 0 128 127.0.0.1:9000 *:* users:(("php-fpm",invalid,8))'}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("PHP 7.4 minimum", True, {"CLI_VERSION": "70400", "FPM_VERSION": "PHP 7.4.0 (fpm-fcgi)"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("future PHP major", True, {"CLI_VERSION": "100000", "FPM_VERSION": "PHP 10.0.0 (fpm-fcgi)"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("old executable after upgrade", True, {"FPM_EXE_TARGET": "/usr/local/sbin/php-fpm (deleted)"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("default named upstream", True, {}, "dft_php;", "127.0.0.1:9000;"),
            ("old CLI", False, {"CLI_VERSION": "70333"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("broken CLI", False, {"CLI_STATUS": "1"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("unparseable CLI", False, {"CLI_VERSION": "PHP 8.4.23"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("old running FPM", False, {"FPM_VERSION": "PHP 7.3.33 (fpm-fcgi)"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("CLI executable is not FPM", False, {"FPM_VERSION": "PHP 8.4.23 (cli)"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("FPM unavailable", False, {"SS_OUTPUT": ""}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("FPM executable fails", False, {"FPM_STATUS": "1"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("listener is not PHP-FPM", False, {"FPM_EXE_TARGET": "/usr/bin/custom-server"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("cannot identify listener", False, {"READLINK_STATUS": "1"}, "127.0.0.1:9000;", "127.0.0.1:9000;"),
            ("custom backend", False, {}, "127.0.0.1:9001;", "127.0.0.1:9000;"),
            ("custom named upstream", False, {}, "dft_php;", "127.0.0.1:9073;"),
            ("mixed named upstream", False, {}, "dft_php;", "127.0.0.1:9000;\nserver 127.0.0.1:9001;"),
        )
        (conf / "503include-only.conf").write_text((ROOT / "config/nginx/503include-only.conf").read_text(encoding="utf-8"), encoding="utf-8")
        php_stock = (ROOT / "config/nginx/php.conf").read_text(encoding="utf-8").replace("/usr/local/nginx/conf/", str(conf) + "/")
        upstream_stock = (ROOT / "config/nginx/default_phpupstream.conf").read_text(encoding="utf-8")
        for label, allowed, overrides, backend, upstream in cases:
            (conf / "php.conf").write_text(php_stock.replace("fastcgi_pass dft_php;", "fastcgi_pass " + backend), encoding="utf-8")
            (conf / "default_phpupstream.conf").write_text(upstream_stock.replace("server 127.0.0.1:9000;", "server " + upstream), encoding="utf-8")
            result = shell(helper + "\nwp_php_preflight\n", **{**defaults, **overrides})
            assert (result.returncode == 0) == allowed, (label, result.stdout, result.stderr)
        variants = (
            ("stock upstream", True, php_stock, upstream_stock, {}),
            ("enabled FastCGI keepalive", True, php_stock.replace("#fastcgi_keep_conn on;", "fastcgi_keep_conn on;"), upstream_stock, {}),
            ("custom timeouts", True, php_stock.replace("360s;", "120s;"), upstream_stock, {}),
            ("inline tuning", True, php_stock.replace("fastcgi_connect_timeout 360s;", "fastcgi_connect_timeout 60s; fastcgi_send_timeout 90s;"), upstream_stock, {}),
            ("custom upstream keepalive", True, php_stock, upstream_stock.replace("keepalive 2;", "keepalive 8;"), {}),
            ("quoted backend", True, php_stock.replace("fastcgi_pass dft_php;", 'fastcgi_pass "dft_php";'), upstream_stock, {}),
            ("directive text in quoted value", True, php_stock.replace("fastcgi_connect_timeout 360s;", 'fastcgi_param EXAMPLE "include bad; fastcgi_pass 127.0.0.1:9073;";'), upstream_stock, {}),
            ("inline old backend after tuning", False, php_stock.replace("fastcgi_connect_timeout 360s;", "fastcgi_connect_timeout 360s; fastcgi_pass 127.0.0.1:9073;"), upstream_stock, {}),
            ("hash in unquoted value", True, php_stock.replace("fastcgi_connect_timeout 360s;", "fastcgi_param EXAMPLE literal#value;"), upstream_stock, {}),
            ("backend hidden after literal hash", False, php_stock + "location /hidden { set $sample literal#value; fastcgi_pass 127.0.0.1:9073;\nreturn 404; }", upstream_stock, {}),
            ("unquoted quote syntax", False, php_stock + 'location /hidden { set $sample literal"; fastcgi_pass 127.0.0.1:9073;"; }', upstream_stock, {}),
            ("variable backend", False, php_stock.replace("fastcgi_pass dft_php;", "fastcgi_pass $backend;"), upstream_stock, {}),
            ("unterminated quote", False, php_stock + 'fastcgi_param EXAMPLE "unterminated', upstream_stock, {}),
            ("unmatched block", False, php_stock + "location /hidden { fastcgi_pass 127.0.0.1:9000;", upstream_stock, {}),
            ("legacy 128k zone", True, php_stock, upstream_stock.replace("256k", "128k"), {}),
            ("comments and whitespace", True, "# local notes\n" + php_stock.replace("    fastcgi_pass dft_php;", "\tfastcgi_pass dft_php;  "), upstream_stock.replace("  server", "\t server"), {}),
            ("GEOIP disabled", True, re.sub(r"(?m)^fastcgi_param GEOIP_", "#fastcgi_param GEOIP_", php_stock), upstream_stock, {}),
            ("SERVER_NAME host variant", True, php_stock.replace("$server_name;", "$http_host;"), upstream_stock, {}),
            ("included additional pool", False, php_stock, upstream_stock.replace("keepalive 2;", "keepalive 2; include /etc/nginx/extra-pool.conf;"), {}),
            ("inline additional pool", False, php_stock, upstream_stock.replace("server 127.0.0.1:9000;", "server 127.0.0.1:9000; server 127.0.0.1:9073;"), {}),
            ("inline additional PHP location", False, php_stock + "location = /legacy.php { fastcgi_pass 127.0.0.1:9073; }\n", upstream_stock, {}),
            ("additional PHP include", False, php_stock + "include /etc/nginx/extra-php.conf;\n", upstream_stock, {}),
            ("inline directive after GEOIP", False, php_stock.replace("$geoip_country_code;", "$geoip_country_code; include /etc/nginx/extra-php.conf;"), upstream_stock, {}),
            ("inactive stock upstream file", False, php_stock, upstream_stock, {"NGINX_DUMP": "# configuration file /etc/nginx/custom.conf:"}),
            ("invalid active configuration", False, php_stock, upstream_stock, {"NGINX_STATUS": "1"}),
        )
        for label, allowed, php_config, upstream, overrides in variants:
            (conf / "php.conf").write_text(php_config, encoding="utf-8")
            (conf / "default_phpupstream.conf").write_text(upstream, encoding="utf-8")
            result = shell(helper + "\nwp_php_preflight\n", **{**defaults, **overrides})
            assert (result.returncode == 0) == allowed, (label, result.stdout, result.stderr)
        (conf / "503include-only.conf").write_text("if ($arg_legacy) { fastcgi_pass 127.0.0.1:9073; }\n", encoding="utf-8")
        result = shell(helper + "\nwp_php_preflight\n", **defaults)
        assert result.returncode == 1 and "503include-only.conf" in result.stdout, (result.stdout, result.stderr)
        print("PASS: PHP preflight accepts verified supported runtimes and rejects unsupported or unknown backends")



def installer_sed(source, text, expected, **variables):
    expressions = re.findall(r'^\s*sed -i ("[^"\n]+"|\'[^\'\n]+\') ', source, re.M)
    assert len(expressions) == expected, expressions
    result = subprocess.run(["bash", "-c", "sed " + " ".join("-e " + item for item in expressions)],
                            input=text, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            env={**ENV, "vhostname": "wp-test.invalid", **variables})
    assert result.returncode == 0, result.stderr
    return result.stdout


def installer_cache_vhost(source, vhost, prefix, cache="redis"):
    # Run the actual HTTP-vhost sed expressions without running an installer.
    marker = "if [[ \"$wpscache\" = '" + cache + "' ]]; then\n    if [ -f \"/usr/local/nginx/conf/conf.d/${vhostname}.conf\" ]; then\n"
    branch = source.split(marker, 1)[1].split("    fi\n", 1)[0]
    return installer_sed(branch, vhost, 7 if cache == "fastcgicache" else 6, WPSUBDIR=prefix)


def check_site_setup():
    # Parts of menu 22 and of a Centmin Mod start, cut out of the source and run with stub programs. All
    # their paths point into a temporary directory.
    def part(text, start, end):
        at = text.index(start)
        return text[at:text.index(end, at) + len(end)]

    def try_files(vhost):
        # number of active try_files directives for each location
        blocks, found = [""], {}
        for line in vhost.splitlines():
            line = line.split("#")[0].strip()
            if line.startswith("location "):
                found[line] = 0
            if line.startswith("try_files "):
                found[next(b for b in reversed(blocks) if b.startswith("location "))] += 1
            if line.endswith("{"):
                blocks.append(line)
            elif line.startswith("}"):
                blocks.pop()
        assert blocks == [""], blocks
        return found

    host = "site.example.org"
    line = {"wp-cron": "1 1 * * * curl http://%s/wp-cron.php?doing_wp_cron\n", "cache": '1 1 * * * echo "%s cacheenabler cron" > /dev/null\n',
            "updater": "1 1 * * * /root/tools/wp_updater_%s.sh >/dev/null 2>&1\n"}
    others = "MAILTO=root\n" + "".join(text % name for text in line.values() for name in (
        "shop." + host, "my-" + host, host + ".sh", host + ".shop", host.replace(".", "-")))
    for name in (*GENERATORS[:2], "tools/nvwp.sh"):
        with tempfile.TemporaryDirectory(prefix="cmm-wp-site-") as directory:
            base = Path(directory).resolve()
            local = [("/usr/local/nginx", str(base / "nginx")), ("/home/nginx", str(base / "home")), ("/root/tools", str(base / "tools")),
                     ("/home/fastcgicache_wp", str(base / "zones"))]
            source = (ROOT / name).read_text(encoding="utf-8")
            for old, new in local:
                source = source.replace(old, new)
            for folder in ("nginx/conf/conf.d", "tools"):
                (base / folder).mkdir(parents=True)
            executable(base / "bin/crontab", 'if [[ "$1" != -l ]]; then cat "$1" > "$CRON.new" && mv "$CRON.new" "$CRON"\n'
                       'elif [[ -n "$CRON_CLOSED" ]]; then echo "crontab: closed" >&2; exit 1\n'
                       'elif [[ -f "$CRON" ]]; then cat "$CRON"\nelse echo "no crontab for root" >&2; exit 1; fi')
            executable(base / "bin/wp", 'echo "wp $1 $2" >> "$CALLS"; [[ "$2" != "$WP_FAILS" ]]')
            if sys.platform == "darwin":
                executable(base / "bin/sed", '[[ "$1" != -i ]] || { shift; set -- -i "" "$@"; }\nexec /usr/bin/sed "$@"')
            cron, calls = base / "cron", base / "calls"

            def run(code, **env):
                return shell('cecho() { echo "$1"; }\n' + code, **{
                    "PATH": str(base / "bin") + os.pathsep + ENV["PATH"], "CRON": str(cron), "CALLS": str(calls), "vhostname": host,
                    "WPSUBDIR": "", "DB": "wpdb1", "ALIAS_MYSQLADMIN": "mysqladmin", "CENTMINLOGDIR": str(base), "wpscache": "n", **env})

            # each cache choice leaves one active try_files in the location of the site, and never two in a location
            for prefix in ("", "/blog") if name in GENERATORS[:2] else ():
                for tag, vhost_file in (("ENSS", host + ".conf"), ("END", host + ".conf"), ("ESS", host + ".ssl.conf")):
                    template = render(heredoc(source, "conf.d/${vhostname}.ssl.conf" if tag == "ESS" else "conf.d/$vhostname.conf", tag),
                                      prefix, vhostname=host, wpsubdir_value=prefix.lstrip("/"))
                    for cache in ("y", "n", "redis", "fastcgicache") if "fastcgi" in name else ("y", "n", "redis"):
                        path = base / "nginx/conf/conf.d" / vhost_file
                        path.write_text(template, encoding="utf-8")
                        for choice in ("fastcgicache", "[nN]", "redis"):
                            start = 'if [[ "$wpscache" = ' + (choice if choice == "[nN]" else "'" + choice + "'") + " ]]; then\n    if [ -f "
                            if start in source:
                                assert run(part(source, start, "\nfi\n"), wpscache=cache, WPSUBDIR=prefix).returncode == 0
                        found = try_files(path.read_text(encoding="utf-8"))
                        assert found["location " + (prefix or "/") + " {"] == 1 and max(found.values()) == 1, (name, tag, prefix, cache, found)
                        path.unlink()

            # the uninstall script removes the cron lines of its own site only, also from a folder that it deleted
            zone_name = part(source, "fastcgicache_name=$(echo ", "\n") if "fastcgi" in name else ""
            write = part(source, 'cecho "Created uninstall script"', "\nEND\n")
            uninstall = run(zone_name + write, ftpuser="ftpu", wpscache="fastcgicache" if zone_name else "n")
            assert uninstall.returncode == 0, uninstall.stderr
            script = (base / "tools" / ("wp_uninstall_" + host + ".sh")).read_text(encoding="utf-8")
            assert subprocess.run(["bash", "-n"], input=script, encoding="utf-8").returncode == 0
            if zone_name:
                # a site with another cache choice has no zone and no folder, also if this shell still knows the name of another site.
                # Without a name a rm would delete the folders of all sites
                folders = base / "zones"
                for cache, known in (("y", ""), ("n", ""), ("redis", ""), ("redis", zone_name), ("fastcgicache", "")):
                    assert run(known + "vhostname=other.example\n" + write, ftpuser="ftpu", wpscache=cache).returncode == 0
                    other = (base / "tools/wp_uninstall_other.example.sh").read_text(encoding="utf-8")
                    assert "pure-pw userdel ftpu" in other and not re.search("keys_zone|wpfastcgi_cache_path|" + re.escape(str(folders)), other), (cache, known, other)

                # its own FastCGI cache zone and folder go, and no other: without the zone of another site Nginx does not start,
                # and with the folder the next site of this name would show old pages
                sites = (host, "shop." + host, host + ".shop")
                for site in sites:
                    added = run(zone_name + part(source, "fastcgicache_zonesetup() {", "\n}\n") + "fastcgicache_zonesetup\n", vhostname=site)
                    assert added.returncode == 0, added.stderr
                    (folders / site.replace(".", "") / "a/bc").mkdir(parents=True)
                    (folders / site.replace(".", "") / "a/bc/page").write_text("302", encoding="utf-8")
                zones = base / "nginx/conf/wpfastcgi_cache_path_includes.conf"
                before = zones.read_text(encoding="utf-8").splitlines()
                assert len(before) == 3, before
                nginx_ran = shutil.which("nginx") is not None

                def nginx_test():
                    if nginx_ran:
                        built = subprocess.run(["nginx", "-V"], encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout
                        (base / "nginx.conf").write_text(
                            "pid %s/pid;\nerror_log stderr;\nevents {}\nhttp {\naccess_log off;\ninclude %s;\n" % (base, zones)
                            + "".join("%s_temp_path %s/%s;\n" % (kind.replace("-", "_"), base, kind) for kind in re.findall(r"--http-([a-z-]+)-temp-path=", built))
                            + "server {\nlisten 127.0.0.1:8099;\n"
                            + "".join("location /%s/ { fastcgi_cache %s; fastcgi_cache_key $uri; fastcgi_pass 127.0.0.1:9000; }\n" % (site, site.replace(".", ""))
                                      for site in sites[1:]) + "}\n}\n", encoding="utf-8")
                        tested = subprocess.run(["nginx", "-t", "-p", str(base), "-c", str(base / "nginx.conf")], encoding="utf-8",
                                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                        assert tested.returncode == 0, tested.stderr
                nginx_test()
                result = run(part(script, "if [ -f " + str(zones), "\n# not in a file"))
                assert result.returncode == 0, result.stderr
                nginx_test()
                assert zones.read_text(encoding="utf-8").splitlines() == before[1:], (name, zones.read_text(encoding="utf-8"))
                left = sorted(str(page.relative_to(folders)) for page in folders.rglob("page"))
                assert left == sorted(site.replace(".", "") + "/a/bc/page" for site in sites[1:]), left
            block = script[script.rindex("\n", 0, script.index("crontab -l")) + 1:script.index("pure-pw userdel")]
            block = 'mkdir "$CRON.dir" && cd "$CRON.dir" && rmdir "$CRON.dir"\n' + block
            own = "".join(text % host for text in line.values())
            for before, after, closed in ((others + own, others, ""), (own, "\n", ""), (None, None, ""), (others + own, others + own, "y")):
                if before is None:
                    cron.unlink()
                else:
                    cron.write_text(before, encoding="utf-8")
                result = run(block, CRON_CLOSED=closed)
                assert (cron.read_text(encoding="utf-8") if cron.exists() else None) == after, (name, before, cron.read_text(encoding="utf-8"))
                assert ("FAILED: the cron jobs of " + host + " are still there" in result.stdout) == bool(closed), result.stdout

            # without WordPress the run says so at its end, and how to go on
            at = source.index('cecho "vhost for $vhostname wordpress setup successfully"')
            ending = source[source.rindex("\nif ", 0, at) + 1:source.index("\nfi\n", at) + 4]
            tail = source[source.rindex("\nif ", 0, source.index('cecho "vhost for $vhostname already exists"')) + 1:]
            tail = tail[:tail.index("\nelse\n") + 1] + 'echo "code $?"\n'
            absent = ("Error: WordPress was not installed on " + host + ", see the messages above\n"
                      "fix the cause, then delete this unfinished site and run the install again:\n"
                      " " + str(base) + "/tools/wp_uninstall_" + host + ".sh\n"
                      "this script does not delete the database wpdb1, to delete it too:\n mysqladmin drop wpdb1\n")

            if name == "tools/nvwp.sh":
                # it adds one cron line, once
                cron.write_text(others, encoding="utf-8")
                add = source[source.rindex("\nif [[", 0, source.index('echo "*/15 * * * * sleep')) + 1:]
                for attempt in range(2):
                    assert run("cd " + str(base) + "\n" + add[:add.index("\nfi\n") + 4]).returncode == 0
                    new = cron.read_text(encoding="utf-8")[len(others):].splitlines()
                    assert len(new) == 1 and "/" + host + "/wp-cron.php" in new[0], (name, attempt, new)

                # after a failure no other file of the site, such as its password file, gets into its web folder
                site, pack = base / "home/domains" / host, base / "good.zip"
                files = {"index.php": "", "readme.html": "", "wp-content/index.php": "", "wp-config-sample.php": "define( 'DB_NAME', 'x' );\n", "wp-settings.php": "good"}
                with zipfile.ZipFile(str(pack), "w") as packed:
                    for file, text in files.items():
                        packed.writestr("wordpress/" + file, text)
                (base / "damaged.zip").write_bytes(pack.read_bytes().replace(b"good", b"evil"))
                executable(base / "bin/wget", '[[ "$WP_FAILS" != download ]] && cp "$ZIP" latest.zip')
                executable(base / "bin/unzip", 'exec "' + sys.executable + '" -m zipfile -e "$2" .')
                executable(base / "bin/chown", ":")
                for fails in ("", "download", "damaged zip", "no web folder"):
                    shutil.rmtree(str(site), ignore_errors=True)
                    (site / "log").mkdir(parents=True)
                    (site / "htpasswd_wplogin").write_text("user:hash\n", encoding="utf-8")
                    if fails != "no web folder":
                        (site / "public").mkdir()
                        (site / "public/index.html").write_text("new site\n", encoding="utf-8")
                    result = run(part(source, "# wp_absent=y: ", "\nfi # wp install if web root exists\n") + ending + tail, WP_FAILS=fails,
                                 ZIP=str(base / "damaged.zip" if fails == "damaged zip" else pack), DBUSER="wpuser1", DBPASS="pass1")
                    found = sorted(str(file.relative_to(site / "public")) for file in (site / "public").rglob("*") if file.is_file())
                    expected = {"": sorted({"index.html", "wp-config.php", *files} - {"readme.html"}), "no web folder": []}.get(fails, ["index.html"])
                    assert found == expected, (name, fails, found, result.stderr)
                    assert ("wordpress setup successfully" in result.stdout, "wordpress setup FAILED" in result.stdout) == (not fails, bool(fails)), result.stdout
                    assert result.stdout.endswith((absent if fails else "") + "code 0\n") and ("Error: " in result.stdout) == bool(fails), result.stdout
                    if not fails:
                        assert "'wpdb1'" in (site / "public/wp-config.php").read_text(encoding="utf-8")
                continue

            # a new site gets its three cron lines, once, beside sites with a similar name
            at = source.index("\\wp core download")
            install = source[source.rindex("\n  fi\n", 0, at) + 6:source.index("\n", source.index("\\wp core install")) + 1]
            (base / "home/domains" / host / "public").mkdir(parents=True)
            cron.write_text(others, encoding="utf-8")
            updater = source[source.rindex("\nif [[", 0, source.index("# making sure wp_updater for several")) + 1:]
            expiry = part(source, 'if [[ "$wpscache" = [nN] ]]; then\n  # cache enabler expiry', "\nfi\n")
            for attempt in range(2):
                assert run(install + expiry + updater[:updater.index("\nfi\n") + 4]).returncode == 0
                now = cron.read_text(encoding="utf-8")
                new = now[len(others):].splitlines()
                assert now.startswith(others) and len(new) == 3, (name, attempt, new)
                for item, words in zip(new, ("/" + host + "/wp-cron.php", '"' + host + ' cacheenabler cron"', "/wp_updater_" + host + ".sh ")):
                    assert words in item, item

            for fails in ("", "download", "config", "install"):
                calls.write_text("", encoding="utf-8")
                result = run(shell_function((ROOT / GENERATORS[0]).read_text(encoding="utf-8"), "wp_purge_notice") + install + ending
                             + "wp_purge_missing=y\nwp_purge_notice\n" + tail, WP_FAILS=fails)
                assert calls.read_text(encoding="utf-8") == "wp core download\nwp core config\nwp core install\n"
                for words in ("wordpress setup successfully", "works, but nothing empties its page cache"):
                    assert (words in result.stdout) == (not fails), (name, fails, result.stdout)
                assert ("wordpress setup FAILED" in result.stdout) == bool(fails), result.stdout
                assert result.stdout.endswith((absent if fails else "") + "code 0\n"), (name, fails, result.stdout)

            # the mail about the site says it too: in its subject and in its first line
            start, end = source.index("\n{\n", source.index("/wpincludes/${vhostname}/wpinfo.sh\nfi\n")) + 1, source.index("\ncp -a /tmp/setupwp.log ")
            executable(base / "bin/sendmail", 'cat > "$MAIL"')
            executable(base / "bin/mail", '{ echo "Subject: $4"; cat; } > "$MAIL"')
            executable(base / "bin/dos2unix", "cat")
            for program in ("sendmail", "mail"):
                mail = source[start:end + 1].replace("/tmp/setupwp.log", str(base / "setupwp.log")).replace(
                    "/usr/sbin/sendmail", str(base / "bin/sendmail" if program == "sendmail" else base / "none"))
                for fails in ("", "download", "config", "install"):
                    result = run("nginx_auditd_sync() { :; }\nwp_purge_notice() { :; }\n" + install + mail, WP_FAILS=fails, MAIL=str(base / "mail"),
                                 WPADMINEMAIL="admin@example.org", WPADMINEMAIL_FROM="root@example.org")
                    text = (base / "mail").read_text(encoding="utf-8")
                    subject, first = [line for line in text[text.index("Subject: "):].splitlines() if line.strip()][:2]
                    assert subject.startswith("Subject: " + host + " Wordpress Install" + (" FAILED " if fails else "ed ")), (name, program, fails, subject)
                    assert first.startswith("WordPress was NOT installed on " + host + ": ") == bool(fails), (name, program, fails, first)

    # a start without nginx.conf restarts nothing. With it, each correction is made once
    source = (ROOT / "inc/cpcheck.inc").read_text(encoding="utf-8")
    https = "fastcgi_param  HTTPS              $https if_not_empty;\n"
    functions = {  # its files before and after a start with nginx.conf
        "update_webp_inc": ({}, {"webp.conf": None}),
        "dft_phpupstream": ({}, {"default_phpupstream.conf": None}),
        "normalize_accept_encoding": ({}, {"normalize_encoding.conf": None}),
        "ngx_brotlibuffersfix": ({"brotli_inc.conf": "brotli_buffers 32 8k;\n"}, {"brotli_inc.conf": "brotli_buffers 1024 8k;\n"}),
        "ngxmaster_openfiles": ({"init": "#!/bin/sh\n"}, {"init": "#!/bin/sh\nulimit -n 524288\n\n"}),
        "fixphpfpm_httpproxy": ({"php.conf": https}, {"php.conf": https + 'fastcgi_param  HTTP_PROXY         "";\n'}),
        "opt_sslcache": ({"ssl_include.conf": "shared:SSL:10m;\n"}, {"ssl_include.conf": None}),
    }
    for function, (before, after) in functions.items():
        with tempfile.TemporaryDirectory(prefix="cmm-wp-start-") as directory:
            base = Path(directory).resolve()
            conf = base / "conf"
            conf.mkdir()
            for name, text in before.items():
                (conf / name).write_text(text, encoding="utf-8")
            body = source[source.index("\n" + function + "() {") + 1:]
            code = (body[:body.index("\n}\n", body.index("cmservice_if_enabled")) + 3]).replace(
                "/usr/local/nginx/conf", str(conf)).replace(r"\/usr\/local\/nginx\/conf", str(conf).replace("/", r"\/")).replace(
                "/usr/local/src/centminmod", str(ROOT)).replace("/etc/init.d/nginx", str(conf / "init")).replace(
                "/root/centminlogs", str(base)).replace("/tmp/phprestart-check", str(base / "phprestart-check"))
            shim = 'sed() { shift; command sed -i "" "${@//\\\\n/\\\\$\'\\n\'}"; }\n' if sys.platform == "darwin" else ""
            code = shim + 'chown() { :; }\nservice() { :; }\nsystemctl() { :; }\ncmservice_if_enabled() { echo "$*" >> "$CALLS"; }\n' + code + function + "\n"
            calls = base / "calls"
            env = {"CALLS": str(calls), "CENTOS_SEVEN": "7", "NGINX_SSLCACHE_ALLOWOVERRIDE": "y"}
            assert shell(code, **env).returncode == 0
            assert not calls.exists(), (function, "without nginx.conf")
            if function != "opt_sslcache":
                # nothing is changed either: the restart that belongs to the change comes with the next start
                assert {p.name: p.read_text(encoding="utf-8") for p in conf.iterdir()} == before, (function, "without nginx.conf")
            (conf / "nginx.conf").write_text("include %s/geoip.conf;\ninclude %s/fastcgi_param_https_map.conf;\n" % (conf, conf), encoding="utf-8")
            for attempt in range(2):
                shell(code, **env)
                restarts = "nginx restart\n" + ("php-fpm restart\n" if function == "fixphpfpm_httpproxy" else "")
                # opt_sslcache restarts Nginx at each start, that is not new
                assert calls.read_text(encoding="utf-8") == restarts * (1 + (attempt and function == "opt_sslcache")), function
                assert sorted(p.name for p in conf.iterdir()) == sorted(["nginx.conf", *after]), function
                for name, text in after.items():
                    assert text in (None, (conf / name).read_text(encoding="utf-8")), (function, (conf / name).read_text(encoding="utf-8"))
    print("PASS: menu 22: one try_files for each cache choice, cron lines and cache zones beside similar names (nginx -t " + ("passed" if nginx_ran else "NOT RUN")
          + "), the end of a run without WordPress, also of nvwp; a start without nginx.conf")


def check_migration():
    source = (ROOT / "inc/cpcheck.inc").read_text(encoding="utf-8")
    assert "wp_config_update || true" in source
    helper = source.split("# Update only recognized WordPress defaults.", 1)[1]
    helper = helper.split("# End WordPress configuration update.", 1)[0]
    helper = "# Update only recognized WordPress defaults." + helper
    assert "python" not in helper.lower(), "Production migration must not require Python"
    # One path rule for both migrations: dotted names are sites; "." and ".." parts never are.
    prefix_rule = re.search(r"^\s*my \$wp_prefix_re = (qr\{.*\});$", source, re.M).group(1)
    prefixes = {"": True, "/blog": True, "/release.v2": True, "/v1.2/news": True, "/.hidden": True,
                "/..x": True, "/": False, "/.": False, "/..": False, "/../x": False, "/a/..": False,
                "/a/./b": False, "/a/../b": False, "/./a": False, "//blog": False, "/blog/": False,
                "/release~v2": False, "/a b": False}
    probe = subprocess.run(["perl", "-e", "my $r = " + prefix_rule + "; while (my $p = <STDIN>) "
                            "{ chomp $p; print(($p =~ $r ? 1 : 0), qq{\\n}) }"],
                           input="".join(p + "\n" for p in prefixes), stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, encoding="utf-8")
    assert probe.returncode == 0, probe.stderr
    assert probe.stdout.split() == ["1" if v else "0" for v in prefixes.values()], \
        list(zip(prefixes, probe.stdout.split()))
    standard = (ROOT / GENERATORS[0]).read_text(encoding="utf-8")
    fastcgi = (ROOT / GENERATORS[1]).read_text(encoding="utf-8")
    oauth_block = r"# WordPress OAuth discovery start\n.*?# WordPress OAuth discovery end\n"
    cases = (
        ("stock SSL", "", "ssl-default"), ("live Lets Encrypt SSL", "", "ssl-live"),
        ("live Lets Encrypt subdirectory SSL", "/blog", "ssl-live"),
        ("custom SSL resolver", "", "ssl-custom-resolver"),
        ("inline SSL resolver directive", "", "ssl-inline-resolver"),
        ("direct TCP Super Cache backend", "", "tcp-wpsc"),
        ("direct TCP PHP backends", "", "tcp-all"),
        ("custom direct TCP backend", "", "tcp-custom"),
        ("inline direct TCP directive", "", "tcp-inline"),
        ("FastCGI defaults", "", "fastcgi-default"),
        ("FastCGI mobile caching enabled", "", "fastcgi-mobile"),
        ("FastCGI custom mobile exclusion", "", "fastcgi-custom-mobile"),
        ("FastCGI customized map include", "", "fastcgi-custom-map-include"),
        ("FastCGI legacy keepalive on", "", "fastcgi-legacy-keepconn"),
        ("Redis root defaults", "", "redis-default"), ("Redis subdirectory defaults", "/blog", "redis-default"),
        ("Redis 6h TTL before OAuth rule", "", "redis-6h"), ("Redis 6h TTL with OAuth rule", "/blog", "redis-6h-oauth"),
        ("Redis 6h TTL in a dotted subdirectory", "/release.v2", "redis-6h"), ("dotted subdirectory defaults", "/v1.2/news", "ok"),
        ("root defaults", "", "ok"), ("subdirectory defaults", "/blog", "ok"),
        ("nested defaults", "/sites/news", "ok"), ("custom wpsecure", "", "custom-security"),
        ("site comments preserved", "", "comments"),
        ("unrelated inline include comment", "", "include-comment"),
        ("unrelated quoted include text", "", "include-text"),
        ("legacy upstream zone", "", "upstream-256k"),
        ("custom upstream", "", "custom-upstream"), ("missing upstream", "", "missing-upstream"),
        ("included upstream backend", "", "include-upstream"), ("second upstream backend", "", "second-upstream"),
        ("legacy compatibility tail", "/blog", "compat-tail"),
        ("custom vhost", "", "custom-vhost"), ("conflicting partial discovery", "", "partial"),
        ("inactive sample", "", "inactive"), ("symlink include", "", "symlink"),
        ("quoted shared consumer", "", "quoted-consumer"), ("glob shared consumer", "", "glob-consumer"),
        ("symlink shared consumer", "", "alias-consumer"),
        ("hardlink include", "", "hardlink"), ("changed home URL", "/blog", "home-mismatch"),
        ("custom shared cache map", "", "custom-map"), ("custom Redis config", "", "custom-redis"),
        ("custom FastCGI gates", "", "custom-php"), ("custom PHP include", "", "custom-dependency"),
        ("validation rollback", "", "invalid-new"), ("reload rollback", "", "reload-fails"),
        ("interrupted replacement rollback", "", "interrupted"),
        ("second signal during rollback", "", "double-interrupted"),
        ("dependency changed before apply", "", "dependency-change"),
        ("invalid existing config", "", "invalid-old"), ("stopped nginx", "", "stopped"),
        ("disabled nginx", "", "disabled"),
        ("update lock held", "", "locked"), ("unavailable log directory", "", "log-unavailable"),
        ("no WordPress include directory", "", "no-wordpress"),
    )
    for label, prefix, mode in cases:
        with tempfile.TemporaryDirectory(prefix="cmm-wp-update-") as directory:
            base = Path(directory).resolve()
            conf, domains = base / "nginx", base / "domains"
            for name in ("nginx/wpincludes/wp-test.invalid", "nginx/conf.d", "lock", "tmp", "logs"):
                (base / name).mkdir(parents=True, exist_ok=True)
            local_helper = helper.replace("/usr/local/nginx/conf", str(conf))
            # Source templates still contain the production include prefix.
            local_helper = local_helper.replace(r"s{\Q" + str(conf) + r"\E}{$conf}g",
                                                r"s{\Q/usr/local/nginx/conf\E}{$conf}g")
            for old, new in (("/home/nginx/domains", str(domains)), ("/var/lock", str(base / "lock")),
                             ("/var/tmp", str(base / "tmp")), ("/run/systemd/system", str(base / "systemd"))):
                local_helper = local_helper.replace(old, new)
            files = {}

            def put(relative, text):
                path = conf / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                text = text.replace("/usr/local/nginx/conf", str(conf))
                path.write_text(text, encoding="utf-8")
                path.chmod(0o640)
                files[path] = text
                return path

            secure_name = "wpincludes/wp-test.invalid/wpsecure_wp-test.invalid.conf"
            new_secure = render(heredoc(standard, "wpsecure_", "EEF"), prefix)
            secure = put(secure_name, re.sub(oauth_block, "", new_secure, flags=re.S))
            vhost = render(heredoc(fastcgi if mode.startswith("fastcgi-") else standard, "conf.d/",
                                   "ESS" if mode.startswith("ssl-") else "ENSS"), prefix,
                           DEDI_LISTEN="listen 80;", NGX_LOGFORMAT="main", wpsubdir_value=prefix.lstrip("/"),
                           COMP_HEADER="#spdy_headers_comp 5", LISTENOPT="ssl", HTTPTWO_ON="http2 on;",
                           SUBDIR_INCLUDE=("include " + str(secure) + ";") if prefix else "",
                           NONSUBDIR_INCLUDE="" if prefix else "include " + str(secure) + ";")
            if mode in ("redis-default", "redis-6h", "redis-6h-oauth"):
                vhost = installer_cache_vhost(standard, vhost, prefix)
            elif mode.startswith("fastcgi-"):
                vhost = installer_cache_vhost(fastcgi, vhost, prefix, "fastcgicache")
                cache_include = render(heredoc(fastcgi, "wpfastcgicache_include_", "FCC"), prefix)
                if mode == "fastcgi-mobile":
                    mobile_sed = "\n".join(line for line in fastcgi.splitlines()
                                            if 'sed -i "s|^if (\\$wpfcgi_cache_mobile' in line)
                    cache_include = installer_sed(mobile_sed, cache_include, 1)
                    assert "#if ($wpfcgi_cache_mobile = 1)" in cache_include
                elif mode == "fastcgi-custom-mobile":
                    cache_include = cache_include.replace("if ($wpfcgi_cache_mobile = 1)", "if ($wpfcgi_cache_mobile = 0)")
                put("wpincludes/wp-test.invalid/wpfastcgicache_include_wp-test.invalid.conf", cache_include)
            elif mode.startswith("ssl-"):
                acme = (ROOT / "addons/acmetool.sh").read_text(encoding="utf-8")
                conversion = acme.split("convert_crtkeyinc() {", 1)[1].split("\n}", 1)[0]
                certs = "\n".join(line for line in vhost.splitlines()
                                  if re.search("ssl_dhparam|ssl_certificate|ssl_trusted_certificate", line)) + "\n"
                vhost = installer_sed(conversion, vhost, 3)
                put("ssl/wp-test.invalid/wp-test.invalid.crt.key.conf", certs)
                put("ssl_include.conf", (ROOT / "config/nginx/ssl_include.conf").read_text(encoding="utf-8"))
                if mode != "ssl-default":
                    live_sed = acme.split("# only enable resolver and ssl_stapling for live ssl certificate deployments", 1)[1].split('        if [ -f ', 1)[0]
                    vhost = installer_sed(live_sed, vhost, 5)
                    assert "\n  resolver " in vhost and "\n  resolver_timeout 10s;" in vhost
                if mode == "ssl-custom-resolver":
                    vhost = vhost.replace("resolver_timeout 10s;", "resolver_timeout 20s;")
                elif mode == "ssl-inline-resolver":
                    vhost = vhost.replace("resolver_timeout 10s;", "resolver_timeout 10s; include /tmp/custom.conf;")
            vhost_path = put("conf.d/wp-test.invalid" + (".ssl.conf" if mode.startswith("ssl-") else ".conf"), vhost)
            for name in ("php.conf", "staticfiles.conf", "drop.conf", "503include-main.conf", "503include-only.conf", "vts_server.conf"):
                put(name, (ROOT / "config/nginx" / name).read_text(encoding="utf-8"))
            put("php-wpsc.conf", (ROOT / "config/nginx/php.conf").read_text(encoding="utf-8"))
            if mode.startswith("tcp-"):
                php_stock = (ROOT / "config/nginx/php.conf").read_text(encoding="utf-8").replace("/usr/local/nginx/conf/", str(conf) + "/")
                # Select the shipped direct TCP alternative, then use the exact
                # WordPress installer command that creates php-wpsc.conf.
                tcp_php = php_stock.replace("    fastcgi_pass dft_php;", "    #fastcgi_pass dft_php;").replace(
                    "    #fastcgi_pass   127.0.0.1:9000;", "    fastcgi_pass   127.0.0.1:9000;")
                host_sed = "\n".join(line for line in standard.splitlines()
                                      if line.startswith('sed -i ') and line.endswith('/usr/local/nginx/conf/php-wpsc.conf'))
                tcp_wpsc = installer_sed(host_sed, tcp_php, 1)
                assert "fastcgi_param  SERVER_NAME        $http_host;" in tcp_wpsc
                if mode == "tcp-custom":
                    tcp_wpsc = tcp_wpsc.replace("127.0.0.1:9000;", "127.0.0.1:9001;")
                elif mode == "tcp-inline":
                    tcp_wpsc = tcp_wpsc.replace("fastcgi_pass   127.0.0.1:9000;", "fastcgi_pass   127.0.0.1:9000; include /tmp/custom.conf;")
                put("php-wpsc.conf", tcp_wpsc)
                if mode == "tcp-all":
                    put("php.conf", tcp_php)
            upstream = "upstream dft_php {\n  zone dftphp_zone 128k;\n  server 127.0.0.1:9000;\n  keepalive 2;\n}\n"
            if mode == "upstream-256k":
                upstream = upstream.replace("128k", "256k")
            elif mode == "custom-upstream":
                upstream = upstream.replace("127.0.0.1:9000", "127.0.0.1:9001")
            elif mode == "include-upstream":
                child = put("additional-php-backend.conf", "server 127.0.0.1:9001;\n")
                upstream = upstream.replace("  keepalive 2;", "  include " + str(child) + ";\n  keepalive 2;")
            elif mode == "second-upstream":
                upstream = upstream.replace("server 127.0.0.1:9000;", "server 127.0.0.1:9000; server 127.0.0.1:9001;")
            if mode != "missing-upstream":
                put("default_phpupstream.conf", upstream)
            if mode in ("redis-default", "redis-6h", "redis-6h-oauth"):
                put("php-rediscache.conf", render(heredoc(standard, "php-rediscache.conf", "HFF"), prefix))
            put("autoprotect/wp-test.invalid/autoprotect-wp-test.invalid.conf", "")
            put("jetpack_whitelist_ip.conf", "allow 127.0.0.1;\ndeny all;\n")
            put("wpincludes/wp-test.invalid/wpsupercache_wp-test.invalid.conf",
                render(heredoc(standard, "wpsupercache_", "EFF"), prefix))
            cache_map = render(heredoc(fastcgi, "wpfastcgi_cache_map.conf", "FCD"))
            old_map = re.sub(r"^\s+~\S*wp-json\S*\s+1;", "    ~^/wp-json                       1;", cache_map, flags=re.M)
            old_map = re.sub(r"^\s+~\S*well-known/oauth-\S*\s+1;\n", "", old_map, flags=re.M)
            map_path = put("wpfastcgi_cache_map.conf", old_map)
            for name in re.findall(r"^\s*include /usr/local/nginx/conf/([^;]+);", cache_map, re.M):
                put(name, "")
            if mode == "fastcgi-custom-map-include":
                put("wpfastcgi_cache_map_include_mobile.conf", "~CustomMobile 1;\n")
            php = render(heredoc(fastcgi, "php-fastcgicache.conf", "HFF"))
            old_php = php.replace(" $http_authorization;", ";")
            if mode == "fastcgi-legacy-keepconn":
                # sites made before the template commented out fastcgi_keep_conn
                old_php = re.sub(r"^(\s*)#(fastcgi_keep_conn\s+on;)", r"\1\2", old_php, flags=re.M)
                assert re.search(r"^\s*fastcgi_keep_conn\s+on;", old_php, re.M)
            php_path = put("wpincludes/wp-test.invalid/php-fastcgicache.conf", old_php)
            redis = render(heredoc(standard, "rediscache_", "XFF"), prefix)
            redis_path = put("wpincludes/wp-test.invalid/rediscache_wp-test.invalid.conf", re.sub(
                r"# Bypass stored and new OAuth discovery responses[^\n]*\nif .*?\n}\n", "", redis, flags=re.S))
            if mode in ("redis-6h", "redis-6h-oauth"):
                # sites made before the TTL fix: the store location passed 6h, which Redis EXPIRE rejects
                old_redis = redis if mode == "redis-6h-oauth" else redis_path.read_text(encoding="utf-8")
                put(str(redis_path.relative_to(conf)), old_redis.replace("redis2_query expire $key 21600;", "redis2_query expire $key 6h;"))
                assert "redis2_query expire $key 6h;" in redis_path.read_text(encoding="utf-8"), label
            wp_config = domains / ("wp-test.invalid/public" + prefix) / "wp-config.php"
            wp_config.parent.mkdir(parents=True)
            wp_config.write_text("<?php\ndefine('DB_NAME', 'wordpress');\ndefine('DB_HOST', 'localhost');\n"
                                 "define('DB_USER', 'wpdb123u456');\ndefine('DB_PASSWORD', 'wpdbSecretp789');\n$table_prefix = 'wp_';\n", encoding="utf-8")
            if mode == "custom-security":
                put(secure_name, secure.read_text(encoding="utf-8") + "location = /custom { return 403; }\n")
            elif mode == "comments":
                put(secure_name, "# My site's configuration notes\n" + secure.read_text(encoding="utf-8"))
            elif mode == "include-comment":
                put("conf.d/unrelated.conf", "server { listen 8090; # include examples are in the guide\n return 200; }\n")
            elif mode == "include-text":
                put("conf.d/unrelated.conf", 'server { set $example literal#include; return 200 "include instructions for setup; { quoted braces; }"; }\n')
            elif mode == "compat-tail":
                put(secure_name, secure.read_text(encoding="utf-8") + r"location ~* /(wp-content)/(.*?)\.(zip|gz|tar|bzip2|7z|txt)$ { deny all; }" + "\n")
            elif mode == "custom-vhost":
                put("conf.d/wp-test.invalid.conf", vhost_path.read_text(encoding="utf-8").replace("server {", "server {\n  auth_basic custom;", 1))
            elif mode == "partial":
                put(secure_name, secure.read_text(encoding="utf-8") + "location = /.well-known/oauth-protected-resource { return 403; }\n")
            elif mode == "custom-map":
                put("wpfastcgi_cache_map.conf", map_path.read_text(encoding="utf-8").replace("~^/wp-json", "~^/custom-json"))
            elif mode == "custom-redis":
                put(str(redis_path.relative_to(conf)), redis_path.read_text(encoding="utf-8").replace("set $skip_cache 0;", "set $skip_cache 1;"))
            elif mode == "custom-php":
                put(str(php_path.relative_to(conf)), php_path.read_text(encoding="utf-8").replace("fastcgi_cache_bypass       ", "fastcgi_cache_bypass       $my_policy "))
            elif mode == "custom-dependency":
                put("php-wpsc.conf", (conf / "php-wpsc.conf").read_text(encoding="utf-8").replace("fastcgi_read_timeout 360s;", "fastcgi_read_timeout 600s;"))
            elif mode in ("symlink", "hardlink"):
                target = base / "original-secure"
                secure.rename(target)
                if mode == "symlink":
                    secure.symlink_to(target)
                else:
                    os.link(target, secure)
            elif mode in ("quoted-consumer", "glob-consumer", "alias-consumer"):
                if mode == "quoted-consumer":
                    include = '"' + str(secure) + '"'
                elif mode == "glob-consumer":
                    include = str(secure.parent / "wpsecure_[w]*.conf")
                else:
                    alias = conf / "shared-security.conf"
                    alias.symlink_to(secure)
                    files[alias] = secure.read_text(encoding="utf-8")
                    include = str(alias)
                put("conf.d/custom-second.conf", "server {\n  listen 8081;\n  include " + include
                    + ";\n  location = /private { return 403; }\n}\n")
            originals = {path: path.read_bytes() for path in files}
            original_modes = {path: path.stat().st_mode for path in files}
            sample = put("wpincludes/wp-test.invalid/wpsecure_wp-test.invalid.conf-generated-sample", secure.read_text(encoding="utf-8"))
            files.pop(sample)
            active = [path for path in files if not (mode == "inactive" and path == secure)]
            dump = base / "nginx.dump"

            def write_dump():
                dump.write_text("".join("# configuration file " + str(path) + ":\n" + path.read_text(encoding="utf-8") + "\n" for path in active), encoding="utf-8")

            write_dump()
            executable(base / "bin/nginx", 'echo "nginx diagnostic stderr" >&2; if [[ "$1" = -T ]]; then [[ "$TEST_MODE" != invalid-old ]] || exit 1; cat "$TEST_BASE/nginx.dump"; if [[ "$TEST_MODE" = dependency-change && -f "$TEST_BASE/dump-read" ]]; then echo "# active dependency changed"; fi; touch "$TEST_BASE/dump-read";\nelif [[ "$1" = -t ]]; then echo "nginx validation stdout"; [[ "$TEST_MODE" != invalid-new ]]; else exit 2; fi')
            executable(base / "bin/flock", '[[ "$TEST_MODE" != locked ]]')
            # Production uses GNU mktemp; macOS can provide it via coreutils.
            if shutil.which("gmktemp"):
                (base / "bin/mktemp").symlink_to(shutil.which("gmktemp"))
            executable(base / "bin/pgrep", '[[ "$TEST_MODE" != stopped ]]')
            url = "https://wp-test.invalid" + ("/different" if mode == "home-mismatch" else prefix)
            executable(base / "bin/mariadb", 'if [[ "$*" = *information_schema* ]]; then printf "BASE TABLE\\tInnoDB\\n0\\n"; else printf "home\\t%s\\nsiteurl\\t%s\\n" "$TEST_SITE_URL" "$TEST_SITE_URL"; fi')
            setup = "\n".join((
                "SCRIPT_DIR=" + shlex.quote(str(ROOT)), "CENTMINLOGDIR=" + shlex.quote(str(base / "logs")),
                "SCRIPT_VERSION=wp-test",
                'cmservice_disabled() { [[ "$TEST_MODE" = disabled ]]; }',
                'cmservice_if_enabled() { echo "reload diagnostic"; echo reload >> "$TEST_BASE/reloads"; if [[ "$TEST_MODE" = reload-fails && ! -f "$TEST_BASE/reload-failed" ]]; then touch "$TEST_BASE/reload-failed"; return 1; fi; }',
            ))
            if mode == "log-unavailable":
                (base / "log-blocked").write_text("existing file", encoding="utf-8")
                setup += "\nCENTMINLOGDIR=" + shlex.quote(str(base / "log-blocked"))
            env = dict(PATH=str(base / "bin") + os.pathsep + ENV["PATH"], TEST_MODE=mode,
                       TEST_BASE=str(base), TEST_SITE_URL=url)
            for name in ("python", "python3"):
                executable(base / "bin" / name, 'echo unexpected-python > "$TEST_BASE/python-called"; exit 99')
            if mode in ("interrupted", "double-interrupted"):
                executable(base / "bin/cp", '/bin/cp "$@" || exit $?; for arg; do target=$arg; done; if [[ "$target" = *.wp-update.* ]]; then if [[ -f "$TEST_BASE/one-write" ]]; then kill -TERM "$PPID"; else touch "$TEST_BASE/one-write"; fi; elif [[ "$TEST_MODE" = double-interrupted && "$target" = *.wp-restore.* ]]; then kill -TERM "$PPID"; fi')
            if mode == "no-wordpress":
                (conf / "wpincludes").rename(base / "saved-wpincludes")
            result = shell(setup + "\n" + local_helper + "\nwp_config_update\n", **env)
            if mode == "no-wordpress":
                (base / "saved-wpincludes").rename(conf / "wpincludes")
                assert not list((base / "lock").iterdir()), label
            assert (result.returncode == 0) == (mode not in ("invalid-new", "reload-fails", "interrupted", "double-interrupted", "dependency-change", "log-unavailable")), (label, result.stdout, result.stderr)
            updated = {path for path in originals if path.read_bytes() != originals[path]}
            if mode in ("invalid-new", "reload-fails", "invalid-old", "stopped", "disabled", "interrupted", "double-interrupted", "dependency-change", "locked", "log-unavailable", "no-wordpress"):
                expected = set()
            else:
                expected = {map_path, php_path, redis_path}
                if mode in ("custom-map", "fastcgi-custom-map-include"):
                    expected -= {map_path, php_path}
                if mode == "custom-redis":
                    expected -= {redis_path}
                if mode == "custom-php":
                    expected -= {php_path}
                if mode in ("ok", "redis-default", "redis-6h", "redis-6h-oauth", "comments", "include-comment", "include-text", "compat-tail", "custom-map", "custom-redis", "custom-php", "upstream-256k",
                            "ssl-default", "ssl-live", "tcp-wpsc", "tcp-all", "fastcgi-default", "fastcgi-mobile", "fastcgi-legacy-keepconn"):
                    expected.add(secure)
            assert updated == expected, (label, sorted(map(str, updated)), sorted(map(str, expected)), result.stdout, result.stderr)
            if mode == "fastcgi-legacy-keepconn":
                migrated = php_path.read_text(encoding="utf-8")
                assert re.search(r"^\s*fastcgi_keep_conn\s+on;", migrated, re.M), label
                assert "$http_authorization" in migrated, label
            if redis_path in updated:
                migrated = redis_path.read_text(encoding="utf-8")
                assert re.findall(r"^\s*redis2_query expire \$key (\S+);", migrated, re.M) == ["21600", "3600"], (label, "Redis TTLs")
                rule_match = re.search(r"# Bypass stored and new OAuth discovery responses[^\n]*\nif .*?\n}\n", redis, re.S)
                assert rule_match, label
                rule = rule_match.group(0)
                assert migrated.count(rule) == 1, (label, "OAuth bypass rule missing or doubled")
            assert result.stderr == "", (label, result.stderr)
            assert not (base / "python-called").exists(), label
            if mode in ("stopped", "disabled", "locked", "no-wordpress"):
                assert result.stdout == "", (label, result.stdout)
            elif not updated:
                assert result.stdout.strip(), (label, "Failure or validation notice missing")
            assert all(path.stat().st_mode == original_modes[path] for path in originals), label
            assert sample.read_bytes() == originals[secure], label
            assert not list((base / "tmp").iterdir()), (label, "Temporary files left behind")
            assert not list(conf.rglob("*.wp-update.*")), (label, "Unfinished replacement left behind")
            assert not list(conf.rglob("*.wp-restore.*")), (label, "Unfinished rollback left behind")
            logs = list((base / "logs").glob("centminmod_wp-test_*_wordpress_config_update.log"))
            assert len(logs) == (0 if mode in ("log-unavailable", "no-wordpress") else 1), (label, logs)
            assert set(logs) == set((base / "logs").glob("*.log")), (label, "Logs must match logrotate's *.log pattern")
            assert not list((base / "logs").glob("*.log.*")), (label, "Legacy log suffix")
            if logs:
                log = logs[0].read_text(encoding="utf-8")
                assert logs[0].stat().st_mode & 0o777 == 0o600, label
                assert "Starting WordPress configuration check:" in log and "Finished WordPress configuration check:" in log, (label, log)
                assert f"status={result.returncode}; committed={'y' if updated else 'n'}" in log, (label, log)
                assert all(secret not in log for secret in ("# configuration file ", "DB_PASSWORD", "wpdbSecretp789")), (label, log)
                assert result.stdout.strip() in log, (label, result.stdout, log)
                if mode in ("stopped", "disabled", "locked"):
                    assert "Skipped:" in log, (label, log)
                else:
                    assert "nginx diagnostic stderr" in log, (label, log)
                if mode == "dependency-change":
                    assert "active configuration changed during preparation" in log, log
                if mode in ("invalid-new", "reload-fails", "interrupted", "double-interrupted"):
                    assert "WordPress configuration rollback:" in log, (label, log)
                if updated or mode in ("invalid-new", "reload-fails"):
                    assert "nginx validation stdout" in log, (label, log)
                if updated or mode == "reload-fails":
                    assert "reload diagnostic" in log, (label, log)
            reloads = (base / "reloads").read_text(encoding="utf-8").count("reload") if (base / "reloads").exists() else 0
            assert reloads == (2 if mode == "reload-fails" else 1 if expected else 0), (label, reloads)
            if updated:
                backups = list((base / "logs").glob("wordpress-config-backup.*"))
                assert len(backups) == 1, label
                assert result.stdout == (f"Updated WordPress configuration ({len(updated)} files). "
                                         f"Backups: {backups[0]}\n"), (label, result.stdout)
                for line in (backups[0] / "manifest").read_text(encoding="utf-8").splitlines():
                    filename, number = line.split("\t")
                    assert (backups[0] / (number + ".conf")).read_bytes() == originals[Path(filename)], label
                    assert "Updated: " + filename in log, (label, log)
                before_repeat = {path: path.read_bytes() for path in originals}
                write_dump()
                again = shell(setup + "\n" + local_helper + "\nwp_config_update\n", **env)
                assert again.returncode == 0, (label, again.stdout, again.stderr)
                assert again.stdout == again.stderr == "", (label, again.stdout, again.stderr)
                assert all(path.read_bytes() == before_repeat[path] for path in originals), label
                assert (base / "reloads").read_text(encoding="utf-8").count("reload") == reloads, label
                assert len(list((base / "logs").glob("wordpress-config-backup.*"))) == 1, label
                repeat_logs = set((base / "logs").glob("*_wordpress_config_update.log")) - set(logs)
                assert len(repeat_logs) == 1, (label, repeat_logs)
                repeat_log = repeat_logs.pop().read_text(encoding="utf-8")
                assert "No configuration changes required or eligible." in repeat_log, (label, repeat_log)
                assert "status=0; committed=n" in repeat_log, (label, repeat_log)
                if mode == "custom-security":
                    assert "customized or partial discovery rules" in repeat_log, repeat_log
                    verbose = shell(setup + "\n" + local_helper + "\nWP_CONFIG_UPDATE_VERBOSE=y wp_config_update\n", **env)
                    assert verbose.returncode == 0 and verbose.stderr == "", (verbose.stdout, verbose.stderr)
                    assert "customized or partial discovery rules" in verbose.stdout, verbose.stdout
                    assert all(path.read_bytes() == before_repeat[path] for path in originals), label
                    assert (base / "reloads").read_text(encoding="utf-8").count("reload") == reloads, label
                    assert len(list((base / "logs").glob("wordpress-config-backup.*"))) == 1, label
            if mode == "invalid-new":
                continued = shell(setup + "\n" + local_helper + "\nwp_config_update || true\necho startup-continued\n", **env)
                assert continued.returncode == 0 and continued.stdout.endswith("startup-continued\n"), (continued.stdout, continued.stderr)
                assert all(path.read_bytes() == originals[path] for path in originals), label
                assert not (base / "python-called").exists(), label
    print("PASS: migration defaults, quiet output, private run logs, customizations, backups, rollback and service state")


def check_wpcli_update():
    # addons/wpcli.sh cli-update and the wp_updater template, with a fake php per version, a fake
    # curl serving local files and a throwaway signing key: never the real /usr/bin/wp or network
    missing = [c for c in ("gpg", "gpgv", "flock", "timeout") if not shutil.which(c)]
    if missing or not sys.platform.startswith("linux"):
        print("SKIP: WP-CLI update checks need Linux with gpg, gpgv, flock and timeout")
        return
    source = (ROOT / "addons/wpcli.sh").read_text(encoding="utf-8")
    templates = {name: (ROOT / name).read_text(encoding="utf-8")
                 for name in ("inc/wpsetup.inc", "inc/wpsetup-fastcgi-cache.inc")}
    assert subprocess.run(["bash", "-n", str(ROOT / "addons/wpcli.sh")]).returncode == 0
    base = Path(tempfile.mkdtemp(prefix="cmmwp", dir="/tmp"))  # short: gpg-agent socket paths
    try:
        gnupg = base / "g"
        gnupg.mkdir(mode=0o700)

        def gpg(*args):
            return subprocess.run(["gpg", "--homedir", str(gnupg), "--batch", "--pinentry-mode", "loopback",
                                   "--passphrase", "", *args], check=True, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, encoding="utf-8").stdout

        keys = {}
        for name in ("good", "rogue"):
            gpg("--quick-gen-key", "WP-CLI %s <%s@wp-cli.invalid>" % (name, name), "rsa2048", "sign", "never")
            listing = gpg("--with-colons", "--list-keys", "%s@wp-cli.invalid" % name)
            keys[name] = re.search(r"^fpr:+([0-9A-F]{40}):", listing, re.M)[1]
        armor = gpg("--armor", "--export", keys["good"])

        tools = base / "tools"  # wpcli.sh's own PATH: fake curl, a decoy php 8.3
        for d in ("tools", "srv/github", "srv/mirror", "tmp", "dest", "site/public", "site/log", "updaters"):
            (base / d).mkdir(parents=True)
        log = base / "calls.log"
        bin_wp = base / "dest/wp"
        phpdirs = {}
        php_src = """echo "$0 $*" >> "$FAKE_LOG"
if [[ $1 = -r ]]; then echo "%d %s"; exit 0; fi
[[ $1 = --ri ]] && exit 1
read -r tag wver wreq wstart < <(sed -n 2p "$1" 2>/dev/null)
[[ $tag = FAKEPHAR && "$(tail -c 4 "$1")" = END. ]] || { echo "PHP Parse error: $1"; exit 255; }
(( %d >= wreq )) || { echo "Error: WP-CLI requires a newer PHP"; exit 255; }
[[ $wstart = ok ]] || { echo "PHP Fatal error: candidate startup"; exit 255; }
case $2 in
  --version) echo "WP-CLI $wver" ;;
  --info) printf 'WP-CLI version:\\t%%s\\n' "$wver" ;;
  plugin) [[ $3 = update && -n $FAKE_PLUGIN_FAIL ]] && { echo "Error: plugin update failed"; exit 1; }; echo "plugin $3 done" ;;
esac
"""
        for tag, vid, ver in (("56", 50640, "5.6.40"), ("7223", 70223, "7.2.23"), ("7224", 70224, "7.2.24"),
                              ("83", 80330, "8.3.30")):
            phpdirs[tag] = base / ("php" + tag)
            phpdirs[tag].mkdir()
            executable(phpdirs[tag] / "php", php_src % (vid, ver, vid))
        executable(tools / "php", php_src % (80330, "8.3.30", 80330))
        executable(tools / "curl", r"""echo "curl $*" >> "$FAKE_LOG"
out='' url=''
while (($#)); do
  case $1 in
    -o) out=$2; shift ;;
    -w|--connect-timeout|--max-time|--retry|--proto|--proto-redir) shift ;;
    -k|--insecure) exit 99 ;;
    -*) ;;
    *) url=$1 ;;
  esac
  shift
done
[[ $url = https://github.com/* && -n $FAKE_GITHUB_DOWN ]] && exit 6
case $url in
  https://github.com/wp-cli/wp-cli/releases/latest) printf 'https://github.com/wp-cli/wp-cli/releases/tag/v%s' "$FAKE_LATEST"; exit 0 ;;
  https://github.com/wp-cli/wp-cli/releases/download/v*/*) f=$FAKE_SRV/github/${url##*/} ;;
  https://parts.centminmod.com/centminmodparts/wp-cli/*) f=$FAKE_SRV/mirror/${url##*/} ;;
  https://raw.githubusercontent.com/wp-cli/wp-cli/main/utils/wp-completion.bash) f=$FAKE_SRV/github/${url##*/} ;;
  *) exit 22 ;;
esac
[[ -f $f ]] || exit 22
cat "$f" > "$out"
""")
        executable(tools / "mail", '{ echo "mail $*"; cat; } > "$FAKE_MAIL"\n')
        executable(tools / "dos2unix", "cat\n")

        # the script under test with its paths and pinned key pointed at the sandbox
        path_line = 'export PATH="/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin:/root/bin"\n'
        key = re.search(r"cat <<'WPCLIKEY'\n(.*?)WPCLIKEY\n", source, re.S)
        swaps = ((path_line, 'export PATH="%s:/usr/sbin:/usr/bin:/sbin:/bin"\n' % tools),
                 ("WPCLI_BIN='/usr/bin/wp'", "WPCLI_BIN='%s'" % bin_wp),
                 ("WPCLI_LOCK='/var/run/centminmod-wpcli-update.lock'", "WPCLI_LOCK='%s'" % (base / "lock")),
                 # FAKE_OLD_CURL / FAKE_OLD_GPG: EL6 curl 7.19 without --proto, EL6/EL7 GnuPG 2.0
                 ("  curl --proto =https -V >/dev/null 2>&1 ||", '  [[ -z "$FAKE_OLD_CURL" ]] ||'),
                 ("  gpg --no-autostart --version >/dev/null 2>&1 ||", '  [[ -z "$FAKE_OLD_GPG" ]] ||'),
                 ("WPCLI_GPG_FPR='63AF7AA15067C05616FDDD88A3A2E8F226F0BC06'", "WPCLI_GPG_FPR='%s'" % keys["good"]),
                 ("CENTMINLOGDIR='/root/centminlogs'", "CENTMINLOGDIR='%s'" % (base / "logs")),
                 ("/root/tools/wp_updater_*.sh", "%s/wp_updater_*.sh" % (base / "updaters")),
                 ("/etc/centminmod/custom_config.inc", str(base / "custom_config.inc")),
                 # the fake curl by path: the caller's php directory goes first in PATH
                 ("  curl ${ipv_forceopt:+-$ipv_forceopt} -fsS", "  %s ${ipv_forceopt:+-$ipv_forceopt} -fsS" % (tools / "curl")),
                 (key[1], armor))
        script = source
        for old, new in swaps:
            assert script.count(old) >= 1, old
            script = script.replace(old, new)
        wpcli = base / "wpcli.sh"
        executable(wpcli, script)

        def phar(ver, req, startup="ok"):
            return "#!/usr/bin/env php\nFAKEPHAR %s %d %s\n%sEND." % (ver, req, startup, "x" * 4096 + "\n")

        def serve(where, name, text, signer="good"):
            target = base / "srv" / where / name
            target.write_text(text, encoding="utf-8")
            if signer:
                gpg("--local-user", keys[signer], "--armor", "--yes", "--detach-sign", "--output",
                    str(target) + ".asc", str(target))

        def reset(existing=None, mode=0o750, pin=""):
            for d in ("srv/github", "srv/mirror"):
                for f in (base / d).iterdir():
                    f.unlink()
            serve("github", "wp-cli-3.0.1.phar", phar("3.0.1", 70224))
            serve("github", "wp-cli-3.0.1.phar.manifest.json", '{\n  "requires_php": "7.2.24"\n}\n', None)
            serve("github", "wp-cli-2.12.0.phar", phar("2.12.0", 50600))
            if bin_wp.exists():
                bin_wp.unlink()
            if existing:
                bin_wp.write_text(existing, encoding="utf-8")
                bin_wp.chmod(mode)
            (base / "custom_config.inc").write_text("WPCLI_VERSION='%s'\n" % pin if pin else "", encoding="utf-8")
            log.write_text("", encoding="utf-8")

        def state():
            if not bin_wp.exists():
                return None
            return bin_wp.read_text(encoding="utf-8"), bin_wp.stat().st_mode & 0o7777

        (base / "empty").mkdir()
        bash = shutil.which("bash")

        def run(php="83", args=("cli-update",), **extra):
            # no php: a PATH with nothing in it, as a host may have a real /usr/bin/php
            env = {"PATH": "%s:/usr/bin:/bin" % phpdirs[php] if php else str(base / "empty"), "LC_ALL": "C",
                   "TMPDIR": str(base / "tmp"), "FAKE_LOG": str(log), "FAKE_SRV": str(base / "srv"),
                   "FAKE_LATEST": "3.0.1", **extra}
            return subprocess.run([bash, str(wpcli), *args], env=env, encoding="utf-8",
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

        def clean(label, proto=True):
            assert sorted(p.name for p in (base / "dest").iterdir()) == (["wp"] if bin_wp.exists() else []), label
            assert not list((base / "tmp").iterdir()), label
            calls = log.read_text(encoding="utf-8")
            assert " -k " not in calls and "--insecure" not in calls, label
            curls = [line for line in calls.splitlines() if line.startswith("curl ")]
            assert all(("--proto =https" in line) == proto for line in curls) and (curls or proto), label

        old, new = phar("2.12.0", 50600), phar("3.0.1", 70224)
        # (label, php, existing, setup, expected exit, expected file afterwards, words in the output)
        cases = (
            ("current PHP updates", "83", old, None, 0, new, "installed WP-CLI 3.0.1"),
            ("PHP 7.2.24 updates", "7224", old, None, 0, new, "installed WP-CLI 3.0.1"),
            ("PHP 7.2.23 keeps 2.x", "7223", old, None, 2, old, "needs PHP 7.2.24 or newer"),
            ("PHP 5.6 keeps 2.x", "56", old, None, 2, old, "keeping the current"),
            ("old PHP, 3.x does not start", "7223", new, None, 1, new, "does not start with"),
            ("no php in PATH", None, old, None, 1, old, "no php in PATH"),
            ("rogue signature", "83", old, "rogue", 2, old, "no valid signature"),
            ("truncated download", "83", old, "truncated", 2, old, "no valid signature"),
            ("missing signature", "83", old, "nosig", 2, old, "cannot download"),
            ("candidate fails startup", "83", old, "startup", 2, old, "does not start with"),
            ("GitHub tampered, mirror good", "83", old, "mirror", 0, new, "from https://parts.centminmod.com"),
            ("GitHub down, no pin", "83", old, "down", 2, old, "cannot find the latest"),
            ("GitHub down, pinned, mirror good", "83", old, "down-pin", 0, new, "from https://parts.centminmod.com"),
            ("pinned 2.12.0 on PHP 5.6", "56", None, "pin-2", 0, old, "installed WP-CLI 2.12.0"),
            ("already current", "83", new, None, 0, new, "already WP-CLI 3.0.1"),
            ("fresh install, PHP 7.2.23", "7223", None, None, 1, None, "is not installed"),
            ("fresh install, current PHP", "83", None, None, 0, new, "installed WP-CLI 3.0.1"),
        )
        for label, php, existing, setup, code, expected, words in cases:
            reset(existing, pin={"down-pin": "3.0.1", "pin-2": "2.12.0"}.get(setup, ""))
            before = state()
            extra = {}
            if setup == "rogue":
                serve("github", "wp-cli-3.0.1.phar", new, "rogue")
            elif setup == "truncated":
                target = base / "srv/github/wp-cli-3.0.1.phar"
                target.write_text(new[:len(new) // 2], encoding="utf-8")
            elif setup == "nosig":
                (base / "srv/github/wp-cli-3.0.1.phar.asc").unlink()
            elif setup == "startup":
                serve("github", "wp-cli-3.0.1.phar", phar("3.0.1", 70224, "fail"))
            elif setup == "mirror":
                serve("github", "wp-cli-3.0.1.phar", new, "rogue")
                serve("mirror", "wp-cli-3.0.1.phar", new)
            elif setup in ("down", "down-pin"):
                extra["FAKE_GITHUB_DOWN"] = "1"
                serve("mirror", "wp-cli-3.0.1.phar", new)
            result = run(php, **extra)
            assert result.returncode == code, (label, result.returncode, result.stdout)
            assert words in result.stdout, (label, result.stdout)
            after = state()
            if code == 0 and before != after:
                assert after == (expected, before[1] if before else 0o700), (label, after)
            else:
                assert after == before, (label, after)  # a failed check never touches the file
            clean(label)
        # old PHP: only the small manifest is fetched, never the 6 MB PHAR
        reset(old)
        run("7223")
        assert ".phar " not in log.read_text(encoding="utf-8").replace(".phar.manifest.json ", ""), log.read_text()

        # the php in the caller's PATH, not the php first in wpcli.sh's own PATH (a decoy 8.3)
        reset(old)
        result = run("7223")
        assert result.returncode == 2 and "PHP: %s/php 7.2.23" % phpdirs["7223"] in result.stdout, result.stdout
        assert str(tools / "php") not in log.read_text(encoding="utf-8")

        # two writers at once: one replaces, the other waits for the lock and finds it current
        reset(old)
        env = {"PATH": "%s:/usr/bin:/bin" % phpdirs["83"], "LC_ALL": "C", "TMPDIR": str(base / "tmp"),
               "FAKE_LOG": str(log), "FAKE_SRV": str(base / "srv"), "FAKE_LATEST": "3.0.1"}
        procs = [subprocess.Popen(["bash", str(wpcli), "cli-update"], env=env, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, encoding="utf-8") for _ in range(2)]
        outputs = [p.communicate()[0] for p in procs]
        assert [p.returncode for p in procs] == [0, 0], outputs
        assert sum("installed WP-CLI 3.0.1" in o for o in outputs) == 1, outputs
        assert state() == (new, 0o750)
        clean("concurrent")

        # wp-completion.bash (sourced by root's .bash_profile): certificate-checked https download into a
        # temp file; a failure warns and leaves no file, so install does not add a dangling source line
        assert "no-check-certificate" not in source.replace(source[source.index("WPCLI_UPDATER_OLD="):
                                                                   source.index("WPCLI_UPDATER_NEW=")], "")
        completion = ("WPCLI_CURL_PROTO='--proto =https --proto-redir =https'\n" + shell_function(script, "wpcli_curl")
                      + shell_function(script, "wpcli_completion") + "wpcli_completion\n")
        comp_dir = base / "completion"
        comp_file = comp_dir / "wp-completion.bash"
        for label, served, present, code, words, extra in (
                ("completion download", "complete -F _wp_complete wp\n", False, 0, "Download done.", {}),
                ("completion download, EL6 curl", "complete -F _wp_complete wp\n", False, 0, "Download done.",
                 {"FAKE_OLD_CURL": "1"}),
                ("completion present", None, True, 0, "[found]", {}),
                ("completion download fails", None, False, 1, "download failed", {}),
                ("completion download empty", "", False, 1, "download failed", {})):
            reset()
            shutil.rmtree(str(comp_dir), ignore_errors=True)
            comp_dir.mkdir()
            if present:
                comp_file.write_text("existing\n", encoding="utf-8")
            if served is not None:
                (base / "srv/github/wp-completion.bash").write_text(served, encoding="utf-8")
            result = shell(completion, WPCLIDIR=str(comp_dir), ipv_forceopt="4", FAKE_LOG=str(log),
                           FAKE_SRV=str(base / "srv"), **extra)
            assert result.returncode == code and words in result.stdout, (label, result.stdout, result.stderr)
            names = sorted(p.name for p in comp_dir.iterdir())
            assert names == (["wp-completion.bash"] if code == 0 else []), (label, names)
            if code == 0:
                assert comp_file.read_text(encoding="utf-8") == ("existing\n" if present else served), label
                assert present or comp_file.stat().st_mode & 0o777 == 0o644, label
            curls = [line for line in log.read_text(encoding="utf-8").splitlines() if line.startswith("curl ")]
            assert len(curls) == (0 if present else 1), (label, curls)
            assert all(("--proto =https" in line) == (not extra) and " -k " not in line for line in curls), (label, curls)

        # EL6 curl without --proto and GnuPG 2.0 without --no-autostart: same signature checks
        for label, setup, code, words in (("old curl+gpg update", None, 0, "installed WP-CLI 3.0.1"),
                                          ("old curl+gpg rogue signature", "rogue", 2, "no valid signature")):
            reset(old)
            if setup == "rogue":
                serve("github", "wp-cli-3.0.1.phar", new, "rogue")
            result = run(FAKE_OLD_CURL="1", FAKE_OLD_GPG="1")
            assert result.returncode == code and words in result.stdout, (label, result.stdout)
            assert state() == ((new if code == 0 else old), 0o750), label
            clean(label, proto=False)

        # the wp_updater template: its PATH picks php, a failure skips plugin updates and is not
        # hidden by tee, and wpcli.sh fix-updater writes the same block into older copies
        new_block = re.search(r"^WPCLI_UPDATER_NEW='(.*?)'$", source, re.M | re.S)[1] + "\n"
        for template, wpsetup in templates.items():
            updater = heredoc(wpsetup, "/wp_updater_", "ENDA")
            rendered = shell("cat <<CMM_TEST_EOF\n" + updater + "CMM_TEST_EOF\n", vhostname="wp-test.invalid",
                             WPSUBDIR="", WPADMINEMAIL="admin@wp-test.invalid", WPADMINEMAIL_FROM="admin@wp-test.invalid",
                             ipv_forceopt="4")
            assert rendered.returncode == 0, rendered.stderr
            rendered = rendered.stdout
            assert rendered.count(new_block) == 1 and "no-check-certificate" not in rendered and "rm -rf /usr/bin/wp" not in rendered
            stock_path = "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/root/bin:/root/bin:/bin\n"
            assert rendered.count(stock_path) == 1
            cron = rendered
            for old_text, new_text in (("/usr/local/src/centminmod/addons/wpcli.sh", str(wpcli)),
                                       ("/usr/bin/wp", str(bin_wp)),
                                       ("/home/nginx/domains/wp-test.invalid", str(base / "site")),
                                       ("/tmp/wp_updater_phpfpm.lock", str(base / "phpfpm.lock")),
                                       ("/usr/sbin/sendmail", str(base / "no-sendmail")),
                                       ("chown -R nginx:nginx", "true")):
                assert old_text in cron, old_text
                cron = cron.replace(old_text, new_text)
            mail = base / "mail.txt"
            for label, php, existing, extra, code, expected, words in (
                    ("cron updates", "83", old, {}, 0, new, "plugin update done"),
                    ("cron PATH PHP 7.2.23 keeps 2.x", "7223", old, {}, 0, old, "plugin update done"),
                    ("cron PATH PHP 7.2.23, 3.x installed", "7223", new, {}, 1, new, "skipping plugin updates"),
                    ("plugin update fails", "83", new, {"FAKE_PLUGIN_FAIL": "1"}, 1, new, "Error: plugin update failed")):
                reset(existing)
                cron_file = base / "cron.sh"
                # the interactive PATH has php 8.3 first; the job runs with the PATH line in its script
                executable(cron_file, cron.replace(stock_path, "PATH=%s:%s:/usr/bin:/bin\n" % (phpdirs[php], tools)))
                assert subprocess.run(["bash", "-n", str(cron_file)]).returncode == 0
                result = subprocess.run([str(cron_file)], env={"PATH": "%s:/usr/bin:/bin" % phpdirs["83"], "LC_ALL": "C",
                                        "TMPDIR": str(base / "tmp"), "FAKE_LOG": str(log), "FAKE_SRV": str(base / "srv"),
                                        "FAKE_LATEST": "3.0.1", "FAKE_MAIL": str(mail), **extra},
                                        encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                assert result.returncode == code, (label, result.returncode, result.stdout)
                sent = mail.read_text(encoding="utf-8")
                assert words in sent and ("FAILED (exit %d)" % code in sent) == (code != 0), (label, sent)
                assert ("plugin update" in log.read_text(encoding="utf-8")) == (words != "skipping plugin updates"), label
                plugin_php = [line.split()[0] for line in log.read_text(encoding="utf-8").splitlines() if " plugin " in line]
                assert set(plugin_php) <= {str(phpdirs[php] / "php")}, (label, plugin_php)
                assert state()[0] == expected, label
                clean(label)

            for wget in ("wget -4v --no-check-certificate", "wget -v --no-check-certificate",
                         "wget -4 -cnv --no-check-certificate", "wget -cnv4 --no-check-certificate"):
                old_block = ("rm -rf /usr/bin/wp\n%s https://raw.github.com/wp-cli/builds/gh-pages/phar/wp-cli.phar"
                             " -O /usr/bin/wp --tries=3\nchmod 0700 /usr/bin/wp\n/usr/bin/wp --info --allow-root\n" % wget)
                target = base / "updaters/wp_updater_wp-test.invalid.sh"
                for f in (base / "updaters").iterdir():
                    f.unlink()
                target.write_text(rendered.replace(new_block, old_block), encoding="utf-8")
                target.chmod(0o700)
                check = run(args=("check-updaters",))
                assert check.returncode == 0 and "old WP-CLI download, refresh with:" in check.stdout, check.stdout
                fixed = run(args=("fix-updater", str(target)))
                assert fixed.returncode == 0 and "refreshed, backup in" in fixed.stdout, fixed.stdout
                assert target.read_text(encoding="utf-8") == rendered and target.stat().st_mode & 0o777 == 0o700, wget
                backups = [p for p in (base / "updaters").iterdir() if p != target]
                assert len(backups) == 1 and backups[0].read_text(encoding="utf-8") == rendered.replace(new_block, old_block)
                again = run(args=("fix-updater", str(target)))
                assert again.returncode == 1 and target.read_text(encoding="utf-8") == rendered, again.stdout
                assert "current (uses wpcli.sh cli-update)" in run(args=("check-updaters",)).stdout
            custom = rendered.replace(new_block, old_block.replace("--tries=3", "--tries=5"))
            target.write_text(custom, encoding="utf-8")
            assert run(args=("fix-updater", str(target))).returncode == 1 and target.read_text(encoding="utf-8") == custom
            assert "customised WP-CLI download" in run(args=("check-updaters",)).stdout
    finally:
        subprocess.run(["gpgconf", "--homedir", str(base / "g"), "--kill", "all"], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        shutil.rmtree(str(base), ignore_errors=True)
    print("PASS: WP-CLI updates: PHP 5.6/7.2.23/7.2.24/8.3, caller PATH php, signature, truncation, startup, "
          "mirror, pin, lock, EL6/EL7 curl+gpg, file kept on failure, wp_updater exit codes (both templates), "
          "fix-updater, wp-completion download")


if __name__ == "__main__":
    check_wpcli_update()
    check_launcher()
    check_templates()
    check_php_preflight()
    check_site_setup()
    check_migration()
