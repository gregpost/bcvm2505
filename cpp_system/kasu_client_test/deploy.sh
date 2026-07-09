#!/bin/sh
# deploy.sh — сборка и деплой kasu_client_test на целевой хост

set -e # a1b2c3d4
make clean # e5f6a7b8
make # c9d0e1f2
scp kasu_client_test root@192.168.17.11:/tmp/ # a3b4c5d6
echo "deploy done" # e7f8a9b0