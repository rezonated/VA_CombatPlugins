#!/usr/bin/env bash
# Copyright (c) 2026 Vanan Andreas.
#
# Runs the VA_Combo Gauntlet nodes in packaged games, which PackageNetTests.ps1 makes. Gauntlet's test nodes run in UAT on Windows, so this
# script starts the roles of each node itself, as the nodes do with -VAComboPackaged: a listen server as a spectator with the server
# controller at 30 frames per second, and the node's clients, all on this machine.
#   RunPackagedNetTests.sh [--clients <package directory>] <package directory> <output directory> <Legacy|Iris> <Off|On> [node ...]
# The server runs from the package directory, and the clients from the --clients package, by default the same one. A package holds
# VA_NetHost.sh for Linux or VA_NetHost.exe for Windows. WSL starts a Windows game through its Windows interop, so one run can mix the two
# systems. That needs WSL's mirrored networking, where both share 127.0.0.1, and an output directory on a Windows drive (/mnt/<drive>/...),
# where the games of both systems read and write the sync markers. Off or On says whether the packages have the GAS plugins, and On selects
# the GAS pawn. Without nodes, all eight run, except VA_ComboCheat and VA_ComboCharge when a package is a Shipping build, which has no
# VA.ComboSequencer.Debug variables for their cheating attackers. Each node gets <output directory>/<node> with the roles' logs, results
# files and sync markers. The script prints one line per node and exits 1 when a node fails. A role passes when its results file ends with
# exit=0 and its process exits with 0.
set -u
# No word of the script is a file pattern
set -f

usage="usage: RunPackagedNetTests.sh [--clients <package directory>] <package directory> <output directory> <Legacy|Iris> <Off|On> [node ...]"
client_package=""
if [ "${1:-}" = "--clients" ]; then
    [ $# -ge 2 ] || { echo "$usage"; exit 2; }
    client_package="$2"; shift 2
fi
if [ $# -lt 4 ]; then
    echo "$usage"
    exit 2
fi
package="$1"; out="$2"; net="$3"; gas="$4"; shift 4
[ -n "$client_package" ] || client_package="$package"
# Absolute paths, because each game starts in its node directory
package=$(realpath -m "$package"); client_package=$(realpath -m "$client_package"); out=$(realpath -m "$out")

# Sets game to the program that starts the game of package $1, windows to 1 for a Windows game and shipping to 1 for a Shipping build
find_game() {
    windows=0; shipping=0
    if [ -x "$1/VA_NetHost.sh" ]; then
        game="$1/VA_NetHost.sh"
        [ -e "$1/VA_NetHost/Binaries/Linux/VA_NetHost-Linux-Shipping" ] && shipping=1
    elif [ -e "$1/VA_NetHost/Binaries/Win64/VA_NetHost-Win64-Shipping.exe" ]; then
        game="$1/VA_NetHost/Binaries/Win64/VA_NetHost-Win64-Shipping.exe"; windows=1; shipping=1
    elif [ -e "$1/VA_NetHost/Binaries/Win64/VA_NetHost.exe" ]; then
        game="$1/VA_NetHost/Binaries/Win64/VA_NetHost.exe"; windows=1
    else
        echo "no VA_NetHost.sh or Windows game in $1"
        exit 2
    fi
}
find_game "$package"; server_game="$game"; server_windows=$windows; server_shipping=$shipping
find_game "$client_package"; client_game="$game"; client_windows=$windows; client_shipping=$shipping

windows_games=""
[ $server_windows -eq 1 ] && windows_games="$(basename "$server_game")"
[ $client_windows -eq 1 ] && windows_games="$windows_games $(basename "$client_game")"
if [ -n "$windows_games" ]; then
    case "$(wslpath -w "$out")" in
    [A-Za-z]:\\*) ;;
    *) echo "a Windows game needs the output directory on a Windows drive, such as /mnt/c/..."; exit 2 ;;
    esac
    # Windows' taskkill, through the Windows PATH that WSL appends by default, or in the default Windows directory
    taskkill=$(command -v taskkill.exe || wslpath -u 'C:\Windows\System32\taskkill.exe')
fi
system() { [ "$1" -eq 1 ] && echo Windows || echo Linux; }
setup="$(system $server_windows) server, $(system $client_windows) clients"

iris=1
[ "$net" = "Legacy" ] && iris=0

map="/Engine/Maps/Entry?game=/Script/VA_ComboSequencerTestRuntime.VA_ComboTestGameMode"
[ "$gas" = "On" ] && map="$map?VAComboPawn=GAS"
connect="open 127.0.0.1:7777"
emulation="NetEmulation.PktLag 150,NetEmulation.PktLoss 5,$connect"

# A node's roles, as in VA_ComboGauntletTests.cs: the scenario, the timeout in seconds, the server controller, and one client per line as
# <controller>|<arguments>|<console commands>
node_setup() {
    scenario=""; timeout=240; server="VA_ComboServer"; clients=()
    case "$1" in
    VA_ComboSmoke) scenario=Smoke; clients=("VA_ComboAttacker|-VAComboPawns=2|$connect" "VA_ComboObserver||$connect") ;;
    VA_ComboCheat) scenario=Cheat; clients=("VA_ComboAttacker|-VAComboPawns=1|$connect") ;;
    VA_ComboLateJoin) scenario=LateJoin; clients=("VA_ComboAttacker|-VAComboPawns=1|$connect" "VA_ComboObserver||") ;;
    VA_ComboLatency) scenario=Latency; clients=("VA_ComboAttacker|-VAComboPawns=2|$emulation" "VA_ComboAttacker|-VAComboPawns=2|$emulation") ;;
    VA_ComboSoak) scenario=Soak; timeout=420
        clients=("VA_ComboAttacker|-VAComboPawns=4|$connect" "VA_ComboAttacker|-VAComboPawns=4|$connect" "VA_ComboAttacker|-VAComboPawns=4|$connect"
            "VA_ComboAttacker|-VAComboPawns=4|$connect") ;;
    VA_ComboCharge) scenario=Charge; clients=("VA_ComboAttacker|-VAComboPawns=2|$emulation" "VA_ComboAttacker|-VAComboPawns=2 -VAComboChargeCheat|$connect") ;;
    VA_ComboEvent) scenario=Event; clients=("VA_ComboAttacker|-VAComboPawns=2|$emulation" "VA_ComboAttacker|-VAComboPawns=2 -VAComboEventCheat|$connect") ;;
    VA_ComboAI) scenario=AI; server="VA_ComboAIServer"; clients=("VA_ComboAIObserver||$connect") ;;
    *) return 1 ;;
    esac
}

nodes=("$@")
if [ ${#nodes[@]} -eq 0 ]; then
    nodes=(VA_ComboSmoke VA_ComboCheat VA_ComboLateJoin VA_ComboLatency VA_ComboSoak VA_ComboCharge VA_ComboEvent VA_ComboAI)
    [ $(( server_shipping + client_shipping )) -gt 0 ] && nodes=(VA_ComboSmoke VA_ComboLateJoin VA_ComboLatency VA_ComboSoak VA_ComboEvent VA_ComboAI)
fi

# The value of <key>= in a results file, the last one when the role wrote it twice. A Windows game ends its lines with \r\n.
result() { grep -a "^$2=" "$1" 2>/dev/null | tail -n 1 | cut -d= -f2- | tr -d '\r'; }

# The node directory as the game sees it: a Windows game gets the Windows form of the path, which also takes / before a file name
role_dir() { if [ "$1" -eq 1 ]; then wslpath -w "$dir"; else echo "$dir"; fi; }

failed=0
for node in "${nodes[@]}"; do
    node_setup "$node" || { echo "$node: unknown node"; failed=1; continue; }
    dir="$out/$node"
    rm -rf "$dir"; mkdir -p "$dir"
    common=(-UseIrisReplication=$iris -VAComboScenario=$scenario -VAComboTimeout=$timeout -nullrhi -nosound -unattended -nosplash -stdout)

    # Each game starts in the node directory, which a Windows game also sees as a Windows path. It leads its own process group, because
    # VA_NetHost.sh starts the Linux game as its child, and a timeout ends the whole group.
    roles=("Server_$server"); pids=()
    server_dir=$(role_dir $server_windows)
    (cd "$dir" && exec setsid "$server_game" "$map?listen?SpectatorOnly=1" "-gauntlet=$server" "${common[@]}" "-VAComboSyncDir=$server_dir" \
        "-VAComboResults=$server_dir/Server_$server.txt" "-VAComboClients=${#clients[@]}" "-userdir=$server_dir/Server_$server" "-ExecCmds=t.MaxFPS 30") \
        > "$dir/Server_$server.log" 2>&1 &
    pids+=($!)
    client_dir=$(role_dir $client_windows)
    for index in "${!clients[@]}"; do
        IFS='|' read -r controller arguments commands <<< "${clients[$index]}"
        role="Client$(( index + 1 ))_$controller"
        roles+=("$role")
        exec_cmds="t.MaxFPS 60"
        [ -n "$commands" ] && exec_cmds="$exec_cmds,$commands"
        # shellcheck disable=SC2086 # the arguments are separate words
        (cd "$dir" && exec setsid "$client_game" "-gauntlet=$controller" "${common[@]}" "-VAComboSyncDir=$client_dir" "-VAComboResults=$client_dir/$role.txt" \
            $arguments "-userdir=$client_dir/$role" "-ExecCmds=$exec_cmds") > "$dir/$role.log" 2>&1 &
        pids+=($!)
    done

    # The controllers end themselves after their timeout. The extra minute covers the start of the processes.
    start=$SECONDS; deadline=$(( SECONDS + timeout + 60 )); killed=0
    while :; do
        running=0
        for pid in "${pids[@]}"; do kill -0 "$pid" 2> /dev/null && running=1; done
        [ $running -eq 0 ] && break
        if [ $SECONDS -gt $deadline ]; then
            for pid in "${pids[@]}"; do kill -- -"$pid" 2> /dev/null; done
            sleep 5
            for pid in "${pids[@]}"; do kill -9 -- -"$pid" 2> /dev/null; done
            killed=1
            # A Windows game can outlive the WSL process that started it, so Windows games also end by file name. No other VA_NetHost game may
            # run on Windows meanwhile.
            for exe in $windows_games; do "$taskkill" /F /IM "$exe" > /dev/null 2>&1; done
            break
        fi
        sleep 1
    done

    passed=1; detail=""
    for index in "${!pids[@]}"; do
        wait "${pids[$index]}"; code=$?
        file="$dir/${roles[$index]}.txt"
        exit_value=$(result "$file" exit)
        [ "$code" = 0 ] && [ "$exit_value" = 0 ] || passed=0
        values=""
        for key in runs_finished runs_complete steps_started rejected graph_running montage_starts first_start_position accepted accepted_early errors \
            ensures charge_role wrong_levels event_role payload_runs ai_runs ai_montage_starts first_start_joined join_played_time; do
            value=$(result "$file" "$key")
            [ -n "$value" ] && values="$values $key=$value"
        done
        detail="$detail; ${roles[$index]} exit $code, results exit ${exit_value:-none} (${values# })"
    done
    [ $killed -eq 1 ] && { passed=0; detail="$detail; killed after $(( SECONDS - start )) s"; }
    [ $passed -eq 1 ] || failed=1
    echo "$node $net GAS$gas, $setup: $([ $passed -eq 1 ] && echo pass || echo FAIL) in $(( SECONDS - start )) s$detail"
done
exit $failed
