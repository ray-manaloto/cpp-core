# shellcheck shell=bash
pc_docker=(env -u DOCKER_CONTEXT "DOCKER_HOST=ssh://${host:?}" docker)
project_login_id() {
  local project="$1" tool="$2" name="proj-${1#*/}" dst="${GUEST_HOME:?}/.$2" inspect
  [[ ${tool} != opencode ]] || dst="${GUEST_HOME}/.local/share/opencode"
  inspect="$("${pc_docker[@]}" container inspect --format \
    '{"Id":{{json .Id}},"Name":{{json .Name}},"Running":{{json .State.Running}},"Project":{{json (index .Config.Labels "io.dotfiles-v2.project")}},"Mounts":{{json .Mounts}}}' "${name}")" || return 1
  jq -ers --arg name "${name}" --arg project "${project}" --arg volume "${name}-${tool}" --arg dst "${dst}" '
		select(length == 1) | .[0]
		| select(.Name == ("/" + $name) and .Running == true and .Project == $project)
		| select(.Mounts | type == "array")
		| select([.Mounts[] | select(.Destination == $dst)] |
			length == 1 and .[0].Type == "volume" and .[0].RW == true and .[0].Name == $volume)
		| .Id | strings | select(test("^[0-9a-f]{64}\\z"))
	' <<<"${inspect}"
}
