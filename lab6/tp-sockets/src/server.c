#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

// network-related headers
#include <netinet/in.h>
#include <sys/socket.h>

#define BUFFER_SIZE 512

static void reap_children(int signal_number) {
  (void)signal_number;
  int saved_errno = errno;

  while (waitpid(-1, NULL, WNOHANG) > 0) {
  }

  errno = saved_errno;
}

static int handle_client(int client_fd) {
  char buffer[BUFFER_SIZE];

  while (1) {
    ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer));
    if (bytes_read == 0)
      return EXIT_SUCCESS;
    if (bytes_read < 0) {
      if (errno == EINTR)
        continue;
      perror("Read failed");
      return EXIT_FAILURE;
    }

    ssize_t bytes_sent = 0;
    while (bytes_sent < bytes_read) {
      ssize_t result = write(client_fd, buffer + bytes_sent, bytes_read - bytes_sent);
      if (result < 0) {
        if (errno == EINTR)
          continue;
        perror("Write failed");
        return EXIT_FAILURE;
      }
      if (result == 0) {
        fprintf(stderr, "Client connection closed during write\n");
        return EXIT_FAILURE;
      }
      bytes_sent += result;
    }
  }
}

int main() {
  int server_fd, client_fd;                    // socket file descriptors
  struct sockaddr_in server_addr = {0};        // server address
  struct sockaddr_in client_addr = {0};        // client address

  // create socket
  server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
    perror("Socket creation failed");
    exit(EXIT_FAILURE);
  }

  int reuse_address = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_address, sizeof(reuse_address)) < 0) {
    perror("Setting socket options failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }

  // set up server address
  server_addr.sin_family      = AF_INET;
  server_addr.sin_port        = htons(12345);
  server_addr.sin_addr.s_addr = INADDR_ANY;

  // bind socket to server address
  if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
    perror("Bind failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }

  // listen for connections
  if (listen(server_fd, 10) < 0) {
    perror("Listen failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }
  printf("Server waiting for connection...\n");

  // collect terminated children so they do not remain as zombie processes
  if (signal(SIGCHLD, reap_children) == SIG_ERR) {
    perror("Signal handler setup failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }

  // the parent accepts connections and creates one child per client
  while (1) {
    socklen_t client_len = sizeof(client_addr);
    client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
    if (client_fd < 0) {
      if (errno == EINTR)
        continue;
      perror("Accept failed");
      continue;
    }

    printf("Client connected\n");

    pid_t child_pid = fork();
    if (child_pid < 0) {
      perror("Fork failed");
      close(client_fd);
      continue;
    }

    if (child_pid == 0) {
      // the child handles only this client and never accepts connections
      close(server_fd);
      int status = handle_client(client_fd);
      close(client_fd);
      _exit(status);
    }

    // the child owns this connection; the parent goes back to accept()
    close(client_fd);
  }

  // unreachable during normal operation; the server is stopped with CTRL+C
  close(server_fd);
  return EXIT_SUCCESS;
}
