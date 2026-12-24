#!/usr/bin/env python3
"""Optional developer checks requiring Python 3.6+; run test-wordpress-config.sh.

Checks templates and PHP preflight without installing or changing a site.
Centmin Mod installation and auto-updates never invoke this test suite.
"""
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("WordPress tests require assertions; run test-wordpress-config.sh without Python -O.")

ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
GENERATORS = (
    "inc/wpsetup.inc",
    "tools/regen_wpsecure.sh",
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


def query_map(text, variable):
    return re.search(r"^map \$args \$" + variable + r" \{\n.*?^\}\n", text, re.M | re.S).group(0)


# tracking names in the stock menu 22 query maps: since 2020 (b7a4b2f5), from e9950e59, and
# from then until 141.00beta01
TRACKING_2020 = ("fbclid", "gclid", "utm")
TRACKING_12 = TRACKING_2020 + ("fb_action_ids", "fb_action_types", "fb_source", "age-verified",
                               "ao_noptimize", "usqp", "cn-reloaded", "_ga", "_ke")
TRACKING_15 = TRACKING_12 + ("mc_cid", "mc_eid", "ref")


def stock_query_map(variable, names, form, width, indent="  "):
    # a query map as the menu 22 template of its time wrote it
    rows = [("default", "0")] + [(form % name, "1") for name in names]
    return "map $args $%s {\n%s}\n" % (variable, "".join(indent + key.ljust(width) + value + ";\n" for key, value in rows))


OLD_FASTCGI_MAP = stock_query_map("wpfcgi_ignorearg", TRACKING_2020, "~*%s", 20, "    ")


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

    source = sources["inc/wpsetup.inc"]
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
    for name in GENERATORS[:1]:
        redis = render(heredoc(sources[name], "rediscache_", "XFF"))
        assert 'if ($request_uri ~ "' + oauth + '") {\n  set $skip_cache 1;\n}' in redis, name
        # Redis EXPIRE takes whole seconds: a duration such as 6h fails and leaves the key with no TTL
        expires = re.findall(r"^\s*redis2_query expire \$key (\S+);", redis, re.M)
        assert expires == ["21600", "3600"], (name, expires)
        for filename, tag in (("php-rediscache.conf", "HFF"), ("php-rediscache-shortttl.conf", "HFI")):
            php = render(heredoc(sources[name], filename, tag))
            assert "srcache_fetch_skip $skip_cache;" in php and "srcache_store_skip $skip_cache;" in php
    assert "-subdir" not in sources["tools/regen_wpsecure.sh"]
    assert 'WPSUBDIR=""' in sources["tools/wp-cache-enabler-generate.sh"]
    print("PASS: Bash syntax, three rendered generators, nested REST/discovery exclusions, cache gates and Redis TTLs")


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
        # PHP-FPM slot backends (inc/php_slot.inc wp_php_select sets WP_PHP_*)
        slot_php = php_stock.replace("fastcgi_pass dft_php;", "fastcgi_pass 127.0.0.1:9074;")
        slot = {"WP_PHP_CLI": str(base / "bin/php"), "WP_PHP_CONF": "php74.conf", "WP_PHP_PORT": "9074",
                "WP_PHP_FPM": "/usr/local/php74/sbin/php-fpm", "WP_PHP_BACKEND": "127.0.0.1:9074",
                "FPM_EXE_TARGET": "/usr/local/php74/sbin/php-fpm", "CLI_VERSION": "70433",
                "FPM_VERSION": "PHP 7.4.33 (fpm-fcgi) (built: test)",
                "SS_OUTPUT": 'LISTEN 0 128 127.0.0.1:9074 0.0.0.0:* users:(("php-fpm",pid=4242,fd=8))'}
        slot_cases = (
            ("PHP slot backend", True, {}, slot_php),
            ("PHP slot include on another slot port", False, {}, slot_php.replace("9074;", "9080;")),
            ("PHP slot backend without WP_PHP_BACKEND", False, {"WP_PHP_BACKEND": ""}, slot_php),
            ("PHP slot backend is compared, not matched", False, {"WP_PHP_BACKEND": "127.0.0.1:90.*"}, slot_php),
            ("PHP slot port served by the primary binary", False, {"FPM_EXE_TARGET": "/usr/local/sbin/php-fpm"}, slot_php),
            ("PHP slot listener only on the primary port", False, {"SS_OUTPUT": defaults["SS_OUTPUT"]}, slot_php),
        )
        for label, allowed, overrides, text in slot_cases:
            (conf / "php74.conf").write_text(text, encoding="utf-8")
            result = shell(helper + "\nwp_php_preflight\n", **{**defaults, **slot, **overrides})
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
    condition = "[nN]" if cache == "enabler" else "'" + cache + "'"
    marker = "if [[ \"$wpscache\" = " + condition + " ]]; then\n    if [ -f \"/usr/local/nginx/conf/conf.d/${vhostname}.conf\" ]; then\n"
    branch = source.split(marker, 1)[1].split("    fi\n", 1)[0]
    return installer_sed(branch, vhost, 6 if cache == "redis" else 5, WPSUBDIR=prefix)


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
    fastcgi = standard
    # phpslot switch (inc/php_slot.inc): its slot list and its two vhost file rewrites
    slot_source = (ROOT / "inc/php_slot.inc").read_text(encoding="utf-8")
    slot_branches = re.search(r"^PHP_SLOT_BRANCHES='([0-9 ]+)'$", slot_source, re.M).group(1)
    switch_sed = re.search(r'^\s*if ! sed -E -i ("s#\(include[^"\n]+") "\$\{files\[@\]\}"; then$', slot_source, re.M).group(1)
    pass_sed = re.search(r'^\s*sed -E -i ("s#\^\(\[\[:space:\]\]\*fastcgi_pass[^"\n]+") "\$fc"$', slot_source, re.M).group(1)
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
        ("FastCGI after Authorization update", "", "fastcgi-auth-done"),
        ("FastCGI tracking map before 141.00beta01", "", "fastcgi-old-ignorearg"),
        ("Cache Enabler root defaults", "", "enabler-default"), ("Cache Enabler subdirectory defaults", "/blog", "enabler-default"),
        ("Cache Enabler site made before 141.00beta01", "/blog", "enabler-old"),
        ("Cache Enabler mobile caching enabled", "", "enabler-nomobile"),
        ("Cache Enabler customized include", "", "enabler-custom"),
        ("Redis root defaults", "", "redis-default"), ("Redis subdirectory defaults", "/blog", "redis-default"),
        ("Redis 6h TTL before OAuth rule", "", "redis-6h"), ("Redis 6h TTL with OAuth rule", "/blog", "redis-6h-oauth"),
        ("Redis 6h TTL in a dotted subdirectory", "/release.v2", "redis-6h"), ("dotted subdirectory defaults", "/v1.2/news", "ok"),
        ("PHP slot root defaults", "", "slot-ok"), ("PHP slot Redis 6h TTL in a subdirectory", "/blog", "slot-redis-6h"),
        ("PHP slot FastCGI defaults", "", "slot-fastcgi-default"), ("PHP slot direct TCP backends", "", "slot-tcp-all"),
        ("PHP slot custom wpsecure", "", "slot-custom-security"), ("PHP slot custom PHP include", "", "slot-custom-dependency"),
        ("PHP slot include not made by phpslot", "", "slot-unmarked"),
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
        # slot-MODE: the MODE site, then switched to PHP slot 84 by phpslot
        slot = mode.startswith("slot-")
        mode = mode[len("slot-"):] if slot else mode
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
            elif mode.startswith("enabler-"):
                vhost = installer_cache_vhost(standard, vhost, prefix, "enabler")
                assert re.search(r"^\s*try_files \$cache_enabler_uri_webp [^\n]*\n\s*open_file_cache off;$", vhost, re.M), label
                ce_include = render(heredoc(standard, "/wpcacheenabler_", "HFA"), prefix)
                if mode == "enabler-old":
                    # sites made before 141.00beta01: no open_file_cache line, and the mobile and
                    # POST checks came before the query string checks
                    vhost = vhost.replace("  open_file_cache off;\n", "")
                    moved = ""
                    for check in (r"^[ \t]*if \(\$cmwpcache_device = mobile\)[^\n]*\n",
                                  r"^[ \t]*if \(\$request_method = POST\) \{\n[^\n]*\n[ \t]*\}\n"):
                        block = re.search(check, ce_include, re.M).group(0)
                        ce_include = ce_include.replace(block, "", 1)
                        moved += block
                    ce_include = ce_include.replace("set $cache_uri $request_uri;\n", "set $cache_uri $request_uri;\n" + moved, 1)
                elif mode == "enabler-nomobile":
                    mobile_sed = "\n".join(line for line in standard.splitlines()
                                            if 'sed -i "s|^    if (\\$cmwpcache_device = mobile)' in line
                                            and "wpcacheenabler_${vhostname}.conf" in line)
                    ce_include = installer_sed(mobile_sed, ce_include, 1)
                    assert "#    if ($cmwpcache_device = mobile)" in ce_include
                elif mode == "enabler-custom":
                    ce_include = ce_include.replace("set $cache_uri $request_uri;\n", "set $cache_uri $request_uri;\n    set $my_policy 1;\n", 1)
                put("wpincludes/wp-test.invalid/wpcacheenabler_wp-test.invalid.conf", ce_include)
            elif mode.startswith("ssl-"):
                acme = (ROOT / "addons/acmetool.sh").read_text(encoding="utf-8")
                # convert_crtkeyinc moves the inline certificate lines to an include with acme_vhost_awk
                inline = base / "ssl-inline.conf"
                inline.write_text(vhost, encoding="utf-8")
                converted = {}
                for part in ("include", "vhost"):
                    result = shell(shell_function(acme, "acme_vhost_awk") + "acme_vhost_awk " + part + " " + shlex.quote(str(inline)),
                                   vhostname="wp-test.invalid")
                    assert result.returncode == 0, (part, result.returncode, result.stderr)
                    converted[part] = result.stdout
                certs, vhost = converted["include"], converted["vhost"]
                assert re.search(r"^\s*ssl_certificate\s", certs, re.M) and re.search(r"^\s*ssl_certificate_key\s", certs, re.M), certs
                assert not re.search(r"^\s*ssl_(certificate|certificate_key|trusted_certificate|dhparam)\s", vhost, re.M), vhost
                assert vhost.count("include /usr/local/nginx/conf/ssl/wp-test.invalid/wp-test.invalid.crt.key.conf;") == 1, vhost
                put("ssl/wp-test.invalid/wp-test.invalid.crt.key.conf", certs)
                put("ssl_include.conf", (ROOT / "config/nginx/ssl_include.conf").read_text(encoding="utf-8"))
                if mode != "ssl-default":
                    live_sed = acme.split("# only enable resolver and ssl_stapling for live ssl certificate deployments", 1)[1].split('        if [ -f ', 1)[0]
                    vhost = installer_sed(live_sed, vhost, 4)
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
            if mode == "fastcgi-old-ignorearg":
                # update_wp_query_maps replaces this map, not the WordPress configuration update
                old_map = old_map.replace(query_map(old_map, "wpfcgi_ignorearg"), OLD_FASTCGI_MAP)
            map_path = put("wpfastcgi_cache_map.conf", old_map)
            for name in re.findall(r"^\s*include /usr/local/nginx/conf/([^;]+);", cache_map, re.M):
                put(name, "")
            if mode == "fastcgi-custom-map-include":
                put("wpfastcgi_cache_map_include_mobile.conf", "~CustomMobile 1;\n")
            php = render(heredoc(fastcgi, "php-fastcgicache.conf", "HFF"))
            # stock sites were made while the template still ignored Set-Cookie
            stock_php = re.sub(r"^(\s*fastcgi_ignore_headers\s+Cache-Control Expires);", r"\1 Set-Cookie;", php, count=1, flags=re.M)
            assert stock_php != php, "historical Set-Cookie fixture not applied"
            old_php = stock_php if mode == "fastcgi-auth-done" else stock_php.replace(" $http_authorization;", ";")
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
            if slot:
                # phpslot's own copies of the PHP includes for slot 84, then its rewrites of
                # the vhost and the site's wpincludes files
                clones = shell("cecho() { echo \"$1\"; }\nsource " + shlex.quote(str(ROOT / "inc/php_slot.inc")) + "\n"
                               "for base in php php-wpsc php-rediscache; do [[ ! -f $NGX/$base.conf ]] || "
                               "php_slot_clone \"$NGX/$base.conf\" \"$NGX/php84${base#php}.conf\" 9084 || exit 1; done\n", NGX=str(conf))
                assert clones.returncode == 0, (label, clones.stdout, clones.stderr)
                for name in ("php84.conf", "php84-wpsc.conf", "php84-rediscache.conf"):
                    if (conf / name).exists():
                        put(name, (conf / name).read_text(encoding="utf-8"))
                if mode == "unmarked":
                    put("php84.conf", (conf / "php84.conf").read_text(encoding="utf-8").split("\n", 1)[1])
                for path in [p for p in list(files) if p.parent == conf / "wpincludes/wp-test.invalid"
                             or p.parent == conf / "conf.d" and p.name.startswith("wp-test.invalid.")]:
                    expression = (pass_sed if path == php_path else switch_sed).replace("/usr/local/nginx/conf", str(conf))
                    switched = subprocess.run(["bash", "-c", "sed -E " + expression], input=path.read_text(encoding="utf-8"),
                                              encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                              env={**ENV, "br": slot_branches.replace(" ", "|"), "new": "84", "port": "9084"})
                    assert switched.returncode == 0, (label, switched.stderr)
                    put(str(path.relative_to(conf)), switched.stdout)
                assert "include " + str(conf) + "/php84.conf;" in secure.read_text(encoding="utf-8"), label
                assert re.search(r"^\s*fastcgi_pass\s+127\.0\.0\.1:9084;", php_path.read_text(encoding="utf-8"), re.M), label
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
                "SCRIPT_VERSION=wp-test", "PHP_SLOT_BRANCHES=" + shlex.quote(slot_branches),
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
                            "ssl-default", "ssl-live", "tcp-wpsc", "tcp-all", "fastcgi-default", "fastcgi-mobile", "fastcgi-legacy-keepconn",
                            "fastcgi-auth-done", "fastcgi-old-ignorearg", "enabler-default", "enabler-old", "enabler-nomobile"):
                    expected.add(secure)
            assert updated == expected, (label, sorted(map(str, updated)), sorted(map(str, expected)), result.stdout, result.stderr)
            if mode == "fastcgi-old-ignorearg":
                migrated = map_path.read_text(encoding="utf-8")
                assert OLD_FASTCGI_MAP in migrated, label
                assert not re.search(r"^\s*~\^/wp-json\s+1;", migrated, re.M), label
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
            if php_path in updated:
                migrated = php_path.read_text(encoding="utf-8")
                assert re.search(r"^\s*fastcgi_ignore_headers\s+Cache-Control Expires;$", migrated, re.M), (label, "Set-Cookie still ignored")
                assert migrated.count("$http_authorization") == 2, (label, "Authorization bypass missing or doubled")
            if slot:
                # a migrated slot site stays on its slot
                for path in updated:
                    text = path.read_text(encoding="utf-8")
                    assert not re.search(r"include " + re.escape(str(conf)) + r"/php(?:-wpsc|-rediscache)?\.conf;", text), (label, path)
                    assert text.count("php84") == originals[path].decode("utf-8").count("php84"), (label, path)
                    assert text.count("127.0.0.1:9084") == originals[path].decode("utf-8").count("127.0.0.1:9084"), (label, path)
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


def check_cache_enabler():
    source = (ROOT / "inc/wpsetup.inc").read_text(encoding="utf-8")
    twin = (ROOT / "tools/wp-cache-enabler-generate.sh").read_text(encoding="utf-8")
    # one include for menu 22, wpcache migrate and the generator: the query string checks come
    # before the mobile and POST checks, so a tracking-only query can't undo them
    for prefix in ("", "/blog", "/sites/news"):
        include = render(heredoc(source, "/wpcacheenabler_", "HFA"), prefix)
        assert include == render(heredoc(twin, "/wpcacheenabler_", "HFA"), prefix), prefix
        order = [include.index(text) for text in ("set $cache_uri $request_uri;", 'if ($query_string != "")', "if ($q_ignorearg)",
                                                  "if ($cmwpcache_device = mobile)", "if ($request_method = POST)",
                                                  "set $cache_enabler_uri ")]
        assert order == sorted(order), (prefix, order)
        assert "set $custom_subdir '" + prefix + "';" in include, prefix

    # one tracking list: the nginx maps, Cache Enabler 1.8's excluded_query_strings and 1.4.9's incl_parameters
    tracking = re.search(r"^wp_ce_tracking='([^'\n]+)'$", source, re.M).group(1)
    ce_maps = [query_map(render(heredoc(text, "wpcacheenabler_map.conf", "HFB")), "q_ignorearg") for text in (source, twin)]
    assert ce_maps[0] == ce_maps[1], "Generators disagree about the Cache Enabler query map"
    fc_map = query_map(render(heredoc(source, "wpfastcgi_cache_map.conf", "FCD")), "wpfcgi_ignorearg")
    assert fc_map.replace("$wpfcgi_ignorearg", "$q_ignorearg") == ce_maps[0], fc_map
    nginx = re.fullmatch(r'map \$args \$q_ignorearg \{\n  default 0;\n  "~(\S+)" 1;\n\}\n', ce_maps[0]).group(1)
    assert nginx == "^(?:(?:" + tracking + ")(?:=[^&]*)?(?:&|$))+$", nginx
    apply = "wp() { printf '%s\\n' \"$*\"; [[ \"$5\" != \"$FAIL_KEY\" ]]; }\nwp_ce_tracking=" + shlex.quote(tracking) + "\n" + shell_function(source, "wp_ce_settings_apply")
    required = ["clear_site_cache_on_saved_post 1", "clear_site_cache_on_saved_comment 1", "clear_site_cache_on_changed_plugin 1",
                "compress_cache 0", "mobile_cache 1"]
    for scope, settings in (("all", required + ["cache_expires 1", "cache_expiry_time 6", "convert_image_urls_to_webp 0"]),
                            ("required", required)):
        for fail_key, status in (("", 0), ("compress_cache", 1)):
            result = shell(apply + "wp_ce_settings_apply " + scope + "\n", FAIL_KEY=fail_key)
            assert result.returncode == status and result.stderr == "", (scope, fail_key, result.stderr)
            calls = result.stdout.splitlines()
            assert calls[:-1] == ["option patch update cache_enabler " + kv + " --format=json --allow-root" for kv in settings], calls
            php = re.fullmatch(r"option patch update cache_enabler excluded_query_strings (\S+) --allow-root", calls[-1]).group(1)
    assert php == "/(?:^|&)(?!(?:" + tracking + ")(?:=|&|$))[^&]/", php
    legacy = re.search(r'^\s*\\wp option update cache-enabler ("\{[^\n]*\}") --format=json --allow-root$', source, re.M).group(1)
    legacy = shell('printf "%s" ' + legacy, wp_ce_tracking=tracking)
    assert legacy.returncode == 0, legacy.stderr
    legacy = json.loads(legacy.stdout)["incl_parameters"]
    assert legacy == "/^(?:" + tracking + ")$/", legacy

    def nginx_tracking(query):
        return re.search(nginx, query) is not None

    def ce_tracking(query):
        # Cache Enabler 1.8 matches the whole query string: a match excludes the page
        return re.search(php[1:-1], query) is None

    def legacy_tracking(query):
        # Cache Enabler 1.4.9 matches each parameter name
        return all(re.search(legacy[1:-1], part.split("=", 1)[0]) for part in query.split("&") if part)

    cases = {
        "utm_source=x": True, "gclid=1&fbclid=2": True, "ref": True, "utm_source=x&": True, "fbclid=a=b": True,
        "mc_cid=1&mc_eid=2&_ga=3&_ke=4": True, "fb_action_ids=1&fb_action_types=2&fb_source=3": True,
        "age-verified=1&usqp=1&cn-reloaded=1&utm_expid=1": True,
        "s=refund": False, "s=utm": False, "utm_source=x&page=2": False, "page=2&utm_source=x": False,
        "fbclidx=1": False, "utm_sourcex=1": False, "UTM_SOURCE=x": False, "utm=1": False, "ao_noptimize=1": False,
        "cmwp_ce_migrate=123": False,
    }
    for query, expected in cases.items():
        assert nginx_tracking(query) == ce_tracking(query) == legacy_tracking(query) == expected, query

    # CMWP_CACHE: empty follows CACHE_ENABLER_LEGACY_CACHE
    check = shell_function(source, "wp_noninteractive_check")
    answers = {"CMWP_DOMAIN": "wp-test.invalid", "CMWP_EMAIL": "admin@wp-test.invalid", "CMWP_SSL": "n", "PUREFTPD_DISABLED": "y"}
    for cache, legacy_cache, expected in (("", "", "cacheenabler"), ("", "n", "cacheenabler"), ("", "y", "cacheenabler-legacy"),
                                          ("cacheenabler", "y", "cacheenabler"), ("cacheenabler-legacy", "n", "cacheenabler-legacy"),
                                          ("fastcgicache", "y", "fastcgicache"), ("cacheenabler-legacyx", "", None),
                                          ("CacheEnabler", "", None), ("legacy", "y", None)):
        result = shell(check + 'wp_noninteractive_check\necho "CMWP_CACHE=$CMWP_CACHE"\n',
                       **answers, CMWP_CACHE=cache, CACHE_ENABLER_LEGACY_CACHE=legacy_cache)
        if expected:
            assert result.returncode == 0 and result.stdout == "CMWP_CACHE=" + expected + "\n", (cache, result.stdout, result.stderr)
        else:
            assert result.returncode == 2 and "CMWP_CACHE='" + cache + "' is not" in result.stdout, (cache, result.stdout)
            assert "CMWP_CACHE=" + cache + "\n" not in result.stdout, cache
    choose = re.search(r'^  case "\$CMWP_CACHE" in\n.*?^  esac\n', source, re.M | re.S).group(0)
    for cache, expected in (("cacheenabler", "n n"), ("cacheenabler-legacy", "n y")):
        result = shell(choose + 'echo "$wpscache $wp_ce_legacy"\n', CMWP_CACHE=cache)
        assert result.returncode == 0 and result.stdout == expected + "\n", (cache, result.stdout, result.stderr)
    version_ok = shell_function(source, "wp_ce_version_ok")
    for version, allowed in (("1.8.0", False), ("1.8.9", False), ("1.8.16", False), ("1.8.17", True), ("1.10.0", True),
                             ("2.0.1", True), ("1.7.9", False), ("1.4.9", False), ("", False), ("1.8.0-beta1", False),
                             ("1.8.18-beta1", False), ("abc", False)):
        result = shell(version_ok + 'wp_ce_version_ok "$V"\n', V=version)
        assert (result.returncode == 0) == allowed, version

    # menu 22 vhosts serve the cache files with open_file_cache off, and wpcache migrate makes an
    # older vhost the same
    assert source.count('sed -i "s|^  #open_file_cache off;|  open_file_cache off;|"') == 2
    migrate_awk = re.search(r"awk '(pending && .*?)' \"\$f\" > \"\$f\.wpcache\"", source, re.S).group(1)

    def migrate_vhost(text):
        result = subprocess.run(["awk", migrate_awk], input=text, encoding="utf-8", stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, env=ENV)
        assert result.returncode == 0, result.stderr
        return result.stdout

    for prefix in ("", "/blog"):
        for tag in ("ENSS", "ESS", "END"):
            vhost = render(heredoc(source, "conf.d/", tag), prefix, DEDI_LISTEN="listen 80;", NGX_LOGFORMAT="main",
                           wpsubdir_value=prefix.lstrip("/"), COMP_HEADER="#spdy_headers_comp 5", LISTENOPT="ssl",
                           HTTPTWO_ON="http2 on;", SUBDIR_INCLUDE="", NONSUBDIR_INCLUDE="")
            installed = installer_cache_vhost(source, vhost, prefix, "enabler")
            active = [line.strip() for line in installed.splitlines() if line.strip() and not line.lstrip().startswith("#")]
            tries = [n for n, line in enumerate(active) if line.startswith("try_files $cache_enabler_uri_webp ")]
            assert tries and [active[n + 1] for n in tries] == ["open_file_cache off;"] * len(tries), (tag, prefix)
            assert active.count("open_file_cache off;") == len(tries), (tag, prefix)
            assert "include /usr/local/nginx/conf/wpincludes/wp-test.invalid/wpcacheenabler_wp-test.invalid.conf;" in active, tag
            assert not any(line.startswith("try_files /wp-content/cache/supercache/") for line in active), tag
            for before in (installed, installed.replace("  open_file_cache off;\n", ""),
                           installed.replace("  open_file_cache off;\n", "  #open_file_cache off;\n")):
                assert migrate_vhost(before) == installed, (tag, prefix)

    # the WordPress updater waits for a wpcache migrate run, and wpcache migrate adds the wait to
    # an older updater
    updater = heredoc(source, "/wp_updater_", "ENDA")
    assert not re.search(r"(?<!\\)(?:\$\(|`)", updater)
    rendered = shell("cat <<CMM_TEST_EOF\n" + updater + "CMM_TEST_EOF\n", vhostname="wp-test.invalid", WPSUBDIR="")
    assert rendered.returncode == 0, rendered.stderr
    rendered = rendered.stdout
    wait = ("# wait for a centmin-cli.sh wpcache migrate run on this site\n"
            "exec 98>/run/centminmod-wpcache-wp-test.invalid.lock\n"
            'flock -w 600 98 || { echo "skipping updates: centmin-cli.sh wpcache migrate wp-test.invalid is still running"; exit 1; }\n')
    assert rendered.count(wait) == 1 and rendered.index(wait) < rendered.index("/usr/bin/wp plugin update --all"), rendered
    assert 'exec 97>"/run/centminmod-wpcache-$1.lock"' in shell_function(source, "wpcache_lock")
    lock = 'wpcache_msg() { echo "$*"; }\n' + shell_function(source, "wpcache_updater_lock")
    with tempfile.TemporaryDirectory(prefix="cmm-wp-updater-") as directory:
        script = Path(directory) / "wp_updater_wp-test.invalid.sh"
        script.write_text(rendered.replace(wait, ""), encoding="utf-8")
        for _ in range(2):
            result = shell(lock + 'wpcache_updater_lock "$UPDATER" wp-test.invalid\n', UPDATER=str(script))
            assert result.returncode == 0 and result.stdout == result.stderr == "", (result.stdout, result.stderr)
            assert script.read_text(encoding="utf-8") == rendered
        assert sorted(p.name for p in Path(directory).iterdir()) == [script.name]

    # wpcache runs WP-CLI as root on files nginx owns: every call adds WP-CLI's direct filesystem
    # filter before WordPress loads, and the files it made go back to nginx
    wpcache = source[source.index("wpcache_detect() {"):source.index("fastcgicache_zonesetup() {")]
    assert "\\wp " not in wpcache and wpcache.count("wpcache_wp ") >= 20
    exec_code = 'WP_CLI::add_wp_hook("filesystem_method", static function () { return "direct"; }, 99);'
    result = shell("wp() { printf '%s\\n' \"$@\"; }\n" + shell_function(source, "wpcache_wp") + "wpcache_wp plugin get cache-enabler\n")
    assert result.returncode == 0 and result.stdout == "--exec=" + exec_code + "\nplugin\nget\ncache-enabler\n", result
    if shutil.which("php"):
        result = subprocess.run(["php", "-l"], input="<?php " + exec_code + "\n", encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        assert result.returncode == 0, (result.stdout, result.stderr)
    for name in ("wpcache_rollback", "wpcache_migrate"):
        assert shell_function(source, name).count('wpcache_chown "$wc"\n') == 1, name

    # the mu-plugin runs on every PHP version menu 22 supports (no ?? before PHP 7)
    muplugin = re.search(r"<<'CMWPCE'\n(.*?\n)CMWPCE\n", source, re.S).group(1)
    assert "??" not in muplugin and "cache_enabler_bypass_cache" in muplugin and "cache_enabler_page_cache_created" in muplugin
    linted = "php -l skipped: no php"
    if shutil.which("php"):
        with tempfile.TemporaryDirectory(prefix="cmm-wp-muplugin-") as directory:
            plugin = Path(directory) / "cmwp-cache-enabler.php"
            plugin.write_text(muplugin, encoding="utf-8")
            result = subprocess.run(["php", "-l", str(plugin)], encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            assert result.returncode == 0, (result.stdout, result.stderr)
        linted = "php -l"
    print("PASS: Cache Enabler include twins and guard order, one tracking list in nginx and both Cache Enabler versions, "
          "CMWP_CACHE, settings, open_file_cache, updater wait, mu-plugin (" + linted + ")")


def check_query_maps():
    source = (ROOT / "inc/cpcheck.inc").read_text(encoding="utf-8")
    assert re.search(r"^  update_wp_query_maps$", source, re.M)
    start = source.index("update_wp_query_maps() {\n")
    fixer = source[start:source.index("\n}\n", source.index("\nCM_WP_QUERY_MAP\n", start)) + 3]
    wpsetup = (ROOT / "inc/wpsetup.inc").read_text(encoding="utf-8")
    ce_file = render(heredoc(wpsetup, "wpcacheenabler_map.conf", "HFB"))
    fc_file = render(heredoc(wpsetup, "wpfastcgi_cache_map.conf", "FCD"))
    ce_new, fc_new = query_map(ce_file, "q_ignorearg"), query_map(fc_file, "wpfcgi_ignorearg")
    first = stock_query_map("q_ignorearg", TRACKING_2020, "~*%s", 20)
    escaped = stock_query_map("q_ignorearg", TRACKING_12, '\\"~*%s\\"', 24)
    quoted = stock_query_map("q_ignorearg", TRACKING_15, '"~*%s"', 22)
    cases = (
        # label, Cache Enabler map, FastCGI map, mode, Cache Enabler map replaced, FastCGI map replaced
        ("first stock maps", first, OLD_FASTCGI_MAP, "ok", True, True),
        ("escaped quote stock map", escaped, fc_new, "ok", True, False),
        ("quoted stock map", quoted, fc_new, "ok", True, False),
        ("current maps", ce_new, fc_new, "ok", False, False),
        ("customised entry", quoted.replace("}\n", '  "~*mycampaign"          1;\n}\n'), OLD_FASTCGI_MAP, "ok", False, True),
        ("customised value", re.sub(r'("~\*ref"\s+)1;', r"\g<1>0;", quoted), fc_new, "ok", False, False),
        ("two maps", first + "\n" + first, fc_new, "ok", False, False),
        ("no Cache Enabler map", None, OLD_FASTCGI_MAP, "ok", False, True),
        ("symlinked map", first, fc_new, "symlink", False, False),
        ("stopped nginx", first, OLD_FASTCGI_MAP, "stopped", True, True),
        ("new map fails nginx -t", first, OLD_FASTCGI_MAP, "invalid-new", False, False),
        ("running configuration fails nginx -t", first, OLD_FASTCGI_MAP, "invalid-old", False, False),
    )
    for label, ce_block, fc_block, mode, ce_replaced, fc_replaced in cases:
        with tempfile.TemporaryDirectory(prefix="cmm-wp-maps-") as directory:
            base = Path(directory).resolve()
            conf, logs, etc = base / "nginx", base / "logs", base / "etc"
            for path in (conf, logs, etc, base / "tmp"):
                path.mkdir()
            ce_path, fc_path = conf / "wpcacheenabler_map.conf", conf / "wpfastcgi_cache_map.conf"
            ce_text = ce_file.replace(ce_new, ce_block) if ce_block else None
            fc_text = fc_file.replace(fc_new, fc_block)
            fc_path.write_text(fc_text, encoding="utf-8")
            if mode == "symlink":
                (base / "shared-map.conf").write_text(ce_text, encoding="utf-8")
                ce_path.symlink_to(base / "shared-map.conf")
            elif ce_text:
                ce_path.write_text(ce_text, encoding="utf-8")
            executable(base / "bin/nginx", 'if [[ "$1" = -t ]]; then n=$(( $(cat "$TEST_BASE/nginx-t" 2>/dev/null || echo 0) + 1 )); '
                       'echo "$n" > "$TEST_BASE/nginx-t"; [[ "$TEST_MODE" != invalid-old ]] || exit 1; '
                       '[[ "$TEST_MODE" != invalid-new || "$n" -eq 1 ]]; else exit 2; fi')
            executable(base / "bin/pgrep", '[[ "$TEST_MODE" != stopped ]]')
            if shutil.which("gmktemp"):
                (base / "bin/mktemp").symlink_to(shutil.which("gmktemp"))
            local_fixer = fixer.replace("/usr/local/nginx/conf", str(conf)).replace("/etc/centminmod", str(etc))
            setup = "\n".join(("SCRIPT_DIR=" + shlex.quote(str(ROOT)), "CENTMINLOGDIR=" + shlex.quote(str(logs)),
                               'cmservice_if_enabled() { echo "$*" >> "$TEST_BASE/reloads"; }', local_fixer))
            env = dict(PATH=str(base / "bin") + os.pathsep + ENV["PATH"], TEST_MODE=mode, TEST_BASE=str(base), TMPDIR=str(base / "tmp"))
            result = shell(setup + "update_wp_query_maps\n", **env)
            assert result.returncode == 0 and result.stderr == "", (label, result.stdout, result.stderr)
            if ce_text:
                target = base / "shared-map.conf" if mode == "symlink" else ce_path
                assert target.read_text(encoding="utf-8") == (ce_text.replace(ce_block, ce_new) if ce_replaced else ce_text), label
            assert fc_path.read_text(encoding="utf-8") == (fc_text.replace(fc_block, fc_new) if fc_replaced else fc_text), label
            reloads = (base / "reloads").read_text(encoding="utf-8").splitlines() if (base / "reloads").exists() else []
            changed = ce_replaced or fc_replaced
            assert reloads == (["nginx reload"] if changed and mode != "stopped" else []), (label, reloads)
            backups = list(logs.iterdir())
            assert len(backups) == (1 if changed or mode == "invalid-new" else 0), (label, backups)
            expected = []
            for path, replaced, variable in ((ce_path, ce_replaced, "q_ignorearg"), (fc_path, fc_replaced, "wpfcgi_ignorearg")):
                if replaced:
                    expected.append("updated the $%s map in %s, backup in %s" % (variable, path, backups[0]))
                    assert (backups[0] / path.name).read_text(encoding="utf-8") == (ce_text if path == ce_path else fc_text), label
            if mode == "invalid-new":
                expected = ["%s: the new $%s map failed nginx -t, original restored" % (path, variable)
                            for path, variable in ((ce_path, "q_ignorearg"), (fc_path, "wpfcgi_ignorearg"))]
            custom = label in ("customised entry", "customised value", "two maps")
            if custom:
                expected.insert(0, "%s: customised $q_ignorearg map left unchanged, see the map menu 22 writes in %s/inc/wpsetup.inc" % (ce_path, ROOT))
            assert result.stdout.splitlines() == expected, (label, result.stdout)
            assert (etc / ".wp-query-map-custom-q_ignorearg").exists() == custom, label
            assert not list((base / "tmp").iterdir()), (label, "Temporary files left behind")
            if mode.startswith("invalid-"):
                continue
            # a second run: maps current or customised, nothing to do or say
            before = {path: path.read_bytes() for path in (ce_path, fc_path) if path.exists()}
            again = shell(setup + "update_wp_query_maps\n", **env)
            assert again.returncode == 0 and again.stdout == again.stderr == "", (label, again.stdout, again.stderr)
            assert all(path.read_bytes() == text for path, text in before.items()), label
            assert len(list(logs.iterdir())) == len(backups), label
            assert ((base / "reloads").read_text(encoding="utf-8").splitlines() if (base / "reloads").exists() else []) == reloads, label
    print("PASS: query map update replaces stock maps from every release, keeps customised maps, validates and reloads once")


def check_wpcli_update():
    # addons/wpcli.sh cli-update and the wp_updater template, with a fake php per version, a fake
    # curl serving local files and a throwaway signing key: never the real /usr/bin/wp or network
    missing = [c for c in ("gpg", "gpgv", "flock", "timeout") if not shutil.which(c)]
    if missing or not sys.platform.startswith("linux"):
        print("SKIP: WP-CLI update checks need Linux with gpg, gpgv, flock and timeout")
        return
    source = (ROOT / "addons/wpcli.sh").read_text(encoding="utf-8")
    wpsetup = (ROOT / "inc/wpsetup.inc").read_text(encoding="utf-8")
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
                 ("WPCLI_LOCK='/run/centminmod-wpcli-update.lock'", "WPCLI_LOCK='%s'" % (base / "lock")),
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

        def clean(label):
            assert sorted(p.name for p in (base / "dest").iterdir()) == (["wp"] if bin_wp.exists() else []), label
            assert not list((base / "tmp").iterdir()), label
            calls = log.read_text(encoding="utf-8")
            assert " -k " not in calls and "--insecure" not in calls, label
            assert all("--proto =https" in line for line in calls.splitlines() if line.startswith("curl ")), label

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
        completion = (shell_function(script, "wpcli_curl") + shell_function(script, "wpcli_completion")
                      + "wpcli_completion\n")
        comp_dir = base / "completion"
        comp_file = comp_dir / "wp-completion.bash"
        for label, served, present, code, words in (
                ("completion download", "complete -F _wp_complete wp\n", False, 0, "Download done."),
                ("completion present", None, True, 0, "[found]"),
                ("completion download fails", None, False, 1, "download failed"),
                ("completion download empty", "", False, 1, "download failed")):
            reset()
            shutil.rmtree(str(comp_dir), ignore_errors=True)
            comp_dir.mkdir()
            if present:
                comp_file.write_text("existing\n", encoding="utf-8")
            if served is not None:
                (base / "srv/github/wp-completion.bash").write_text(served, encoding="utf-8")
            result = shell(completion, WPCLIDIR=str(comp_dir), ipv_forceopt="4", FAKE_LOG=str(log),
                           FAKE_SRV=str(base / "srv"))
            assert result.returncode == code and words in result.stdout, (label, result.stdout, result.stderr)
            names = sorted(p.name for p in comp_dir.iterdir())
            assert names == (["wp-completion.bash"] if code == 0 else []), (label, names)
            if code == 0:
                assert comp_file.read_text(encoding="utf-8") == ("existing\n" if present else served), label
                assert present or comp_file.stat().st_mode & 0o777 == 0o644, label
            curls = [line for line in log.read_text(encoding="utf-8").splitlines() if line.startswith("curl ")]
            assert len(curls) == (0 if present else 1), (label, curls)
            assert all("--proto =https" in line and " -k " not in line for line in curls), (label, curls)

        # the wp_updater template: its PATH picks php, a failure skips plugin updates and is not
        # hidden by tee, and wpcli.sh fix-updater writes the same block into older copies
        new_block = re.search(r"^WPCLI_UPDATER_NEW='(.*?)'$", source, re.M | re.S)[1] + "\n"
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
                                   ("/run/centminmod-wpcache-", str(base / "run-")),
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
          "mirror, pin, lock, file kept on failure, wp_updater exit codes, fix-updater, wp-completion download")


if __name__ == "__main__":
    check_wpcli_update()
    check_launcher()
    check_templates()
    check_cache_enabler()
    check_query_maps()
    check_php_preflight()
    check_migration()
