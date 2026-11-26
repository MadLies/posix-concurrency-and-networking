mkdir -p out
gcc --std=c11 src/client.c        -o out/client
gcc --std=c11 src/server.c        -o out/server
gcc --std=c11 src/server_select.c -o out/server_select
