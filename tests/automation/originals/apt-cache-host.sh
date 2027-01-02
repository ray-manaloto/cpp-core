# shellcheck shell=bash
pc_apt_cache_url() {
  local host="$1" url
  case "${host}" in '['*) ;; *:*) host="[${host}]" ;; esac
  url="http://${host}:3142"
  if curl -fsS --noproxy '*' --max-time 2 "${url}/healthz" >/dev/null 2>&1; then
    printf 'apt cache: using %s (healthz ok)\n' "${url}" >&2
    printf '%s\n' "${url}"
    return 0
  fi
  printf 'apt cache: %s is unreachable; building without the cache\n' "${url}" >&2
  return 0
}
