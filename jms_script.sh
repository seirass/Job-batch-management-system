#!/bin/bash

DIR_PATH=""
COMMAND=""
N_VALUE=0

# Handle command line arguments using getopts
while getopts "l:c:" opt; do
  case $opt in
    l) DIR_PATH=$OPTARG ;;
    c) COMMAND=$OPTARG ;;
    *) echo "Usage: $0 -l <path> -c <command>"; exit 1 ;;
  esac
done

if [ -z "$DIR_PATH" ] || [ -z "$COMMAND" ]; then
    echo "Error: Flags -l (path) and -c (command) are required."
    echo "Usage: $0 -l <path> -c <command> [n]"
    exit 1
fi

if [ ! -d "$DIR_PATH" ]; then
    echo "Error: Directory '$DIR_PATH' does not exist."
    exit 1
fi

case $COMMAND in
  "list")
    echo "Listing job directories in $DIR_PATH:"
    ls -d "$DIR_PATH"/*/ 2>/dev/null
    ;;

  "size")
    shift $((OPTIND-1))
    N_VALUE=$1

    if [ -n "$N_VALUE" ]; then
        du -sb "$DIR_PATH"/*/ 2>/dev/null | sort -n | tail -n "$N_VALUE"
    else
        # Sort all directories by size in ascending order
        du -sb "$DIR_PATH"/*/ 2>/dev/null | sort -n
    fi
    ;;

  "purge")
    echo "Deleting all job directories in $DIR_PATH..."
    rm -rf "${DIR_PATH:?}"/*
    echo "Purge completed."
    ;;

  *)
    echo "Unknown command: $COMMAND. Allowed: list, size, purge."
    exit 1
    ;;
esac
