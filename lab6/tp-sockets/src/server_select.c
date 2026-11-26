#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <unistd.h>

// network-related headers
#include <netinet/in.h>
#include <sys/socket.h>

#define BUFFER_SIZE 512
#define MAX_CLIENTS 64
#define MESSAGE_SIZE (BUFFER_SIZE + 64)

static int write_all(int fd, const char* buffer, ssize_t size) {
  ssize_t sent = 0;

  while (sent < size) {
    ssize_t result = write(fd, buffer + sent, size - sent);
    if (result < 0) {
      if (errno == EINTR)
        continue;
      return -1;
    }
    if (result == 0)
      return -1;

    sent += result;
  }

  return 0;
}

static int recompute_max_fd(int server_fd, const int client_fds[]) {
  int max_fd = server_fd;

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (client_fds[i] > max_fd)
      max_fd = client_fds[i];
  }

  return max_fd;
}

static void close_client(int client_index, int client_fds[], fd_set* master_set, int server_fd, int* max_fd) {
  int client_fd = client_fds[client_index];

  close(client_fd);
  FD_CLR(client_fd, master_set);
  client_fds[client_index] = -1;
  if (client_fd == *max_fd)
    *max_fd = recompute_max_fd(server_fd, client_fds);
}

static void broadcast_message(int sender_index, int client_fds[], fd_set* master_set,
                              int server_fd, int* max_fd, const char* buffer, ssize_t size) {
  char message[MESSAGE_SIZE];
  int message_size = snprintf(message, sizeof(message), "[Client %d]: %.*s",
                              sender_index + 1, (int)size, buffer);

  if (message_size < 0)
    return;
  if ((size_t)message_size >= sizeof(message))
    message_size = (int)sizeof(message) - 1;

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (i == sender_index || client_fds[i] < 0)
      continue;

    if (write_all(client_fds[i], message, message_size) < 0) {
      perror("Broadcast failed");
      close_client(i, client_fds, master_set, server_fd, max_fd);
    }
  }
}

int main() {
  int server_fd, client_fds[MAX_CLIENTS];      // socket file descriptors
  fd_set readfds, master_set;                  // file descriptors sets
  struct sockaddr_in server_addr = {0};        // server address
  struct sockaddr_in client_addr = {0};        // client address
  char buffer[BUFFER_SIZE];                    // common read buffer
  int max_fd;

  // initialize the client file descriptor array
  for (int i = 0; i < MAX_CLIENTS; i++) {
    client_fds[i] = -1;
  }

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

  if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
    perror("Signal handler setup failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }

  // set up server address
  server_addr.sin_family      = AF_INET;
  server_addr.sin_port        = htons(12345);
  server_addr.sin_addr.s_addr = INADDR_ANY;

  // bind socket
  if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
    perror("Bind failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }

  // listen
  if (listen(server_fd, 10) < 0) {
    perror("Listen failed");
    close(server_fd);
    exit(EXIT_FAILURE);
  }

  printf("Server waiting for connections...\n");

  // initialize the master fd set
  FD_ZERO(&master_set);
  FD_SET(server_fd, &master_set);
  max_fd = server_fd;

  while (1) {
    readfds = master_set; // `select` modifies the set it accesses, so we work on a copy

    // examine descriptors to see if any are ready
    int ready = select(max_fd + 1, &readfds, NULL, NULL, NULL);
    if (ready < 0) {
      if (errno == EINTR)
        continue;
      perror("Select failed");
      break;
    }

    // handle incoming connections
    if (FD_ISSET(server_fd, &readfds)) {
      socklen_t client_len = sizeof(client_addr);
      int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
      if (client_fd < 0) {
        if (errno != EINTR)
          perror("Accept failed");
      } else {
        int client_index = -1;
        for (int i = 0; i < MAX_CLIENTS; i++) {
          if (client_fds[i] < 0) {
            client_index = i;
            break;
          }
        }

        if (client_index < 0) {
          fprintf(stderr, "Too many clients connected\n");
          close(client_fd);
        } else {
          client_fds[client_index] = client_fd;
          FD_SET(client_fd, &master_set);
          if (client_fd > max_fd)
            max_fd = client_fd;
          printf("Client connected\n");
        }
      }
    }

    // handle incoming messages
    for (int i = 0; i < MAX_CLIENTS; i++) {
      int client_fd = client_fds[i];
      if (client_fd < 0 || !FD_ISSET(client_fd, &readfds))
        continue;

      ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer));
      if (bytes_read < 0) {
        if (errno == EINTR)
          continue;
        perror("Read failed");
      }

      if (bytes_read <= 0) {
        close_client(i, client_fds, &master_set, server_fd, &max_fd);
        printf("Client disconnected\n");
        continue;
      }

      broadcast_message(i, client_fds, &master_set, server_fd, &max_fd, buffer, bytes_read);
    }
  }

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (client_fds[i] >= 0)
      close(client_fds[i]);
  }
  close(server_fd);
  return 0;
}
