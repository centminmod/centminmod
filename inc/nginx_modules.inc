function funct_nginxmodules {

    # nginx Modules
    cd ${DIR_TMP}

    if [[ -s "$NGX_FANCYINDEXLINKFILE" ]] && tar -tzf "$NGX_FANCYINDEXLINKFILE" >/dev/null 2>&1; then
        cecho "ngx-fancyindex ${NGINX_FANCYINDEXVER} Archive found, skipping download..." $boldgreen
    elif ! wget --progress=bar -O "${NGX_FANCYINDEXLINKFILE}" "${NGX_FANCYINDEXLINK}" --tries=3 || ! tar -tzf "$NGX_FANCYINDEXLINKFILE" >/dev/null 2>&1; then
        # wget -O leaves an empty file behind when the download fails
        rm -f "$NGX_FANCYINDEXLINKFILE"
        cecho "Error: ${NGX_FANCYINDEXLINKFILE} download failed or invalid archive." $boldgreen
        return 1
    fi

    tar zvxf "$NGX_FANCYINDEXLINKFILE" || return 1

    if [ -s "$NGX_CACHEPURGEFILE" ]; then
        cecho "ngx_cache_purge 2.1 Archive found, skipping download..." $boldgreen
    else
        download_cmd "$NGX_CACHEPURGE" $WGETRETRY
    fi

    tar zvxf "$NGX_CACHEPURGEFILE"

    if [ -s Nginx-accesskey-2.0.5.tar.gz ]; then
        cecho "Nginx-accesskey 2.0.3 Archive found, skipping download..." $boldgreen
    else
        download_cmd "$NGX_ACCESSKEYLINK" $WGETRETRY
    fi

    tar zvxf "$NGX_ACCESSKEYLINKFILE"

}