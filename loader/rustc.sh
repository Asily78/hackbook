#!/bin/sh
# Keeps the names of folders on this computer out of the loader
exec "$@" "--remap-path-prefix=$HOME=home"
