#!/bin/sh
# build_deploy.sh — сборка и деплой kasu_test на целевой хост

set -e
make clean
make
scp kasu_test root@192.168.17.246:/tmp/
echo "deploy done"