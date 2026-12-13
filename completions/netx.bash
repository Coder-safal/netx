_netx_complete() {
    local current="${COMP_WORDS[COMP_CWORD]}"
    local commands='dns http tls diagnose check tcp ports ping trace'
    if (( COMP_CWORD == 1 )); then
        COMPREPLY=( $(compgen -W "$commands --help -h --version -V" -- "$current") )
        return
    fi
    case "${COMP_WORDS[COMP_CWORD-1]}" in
        --type) COMPREPLY=( $(compgen -W 'A AAAA CNAME MX NS TXT SOA CAA PTR' -- "$current") ); return ;;
        --ca-file) COMPREPLY=( $(compgen -f -- "$current") ); return ;;
    esac
    local options='--help -h --json --timeout'
    local families='-4 -6 --ipv4 --ipv6'
    case "${COMP_WORDS[1]}" in
        dns) options+=' --type --server --compare' ;;
        http) options+=' --max-redirects --max-body --ca-file '"$families" ;;
        tls) options+=' --chain --ca-file '"$families" ;;
        diagnose|check) options+=' --deployment --chain --ca-file --max-redirects --max-body '"$families" ;;
        tcp) options+=' --ports '"$families" ;;
        ports) options="--help -h --json --established --port $families" ;;
        ping) options+=' --count --port '"$families" ;;
        trace) options+=' --max-hops '"$families" ;;
    esac
    COMPREPLY=( $(compgen -W "$options" -- "$current") )
}
complete -F _netx_complete netx
