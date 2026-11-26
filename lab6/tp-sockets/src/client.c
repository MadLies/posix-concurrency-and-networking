#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

// network-related headers
#include <netinet/in.h>
#include <sys/socket.h>

#define BUFFER_SIZE 512

int main() {
  fd_set fds;
  int client_fd;                      // socket file descriptor
  struct sockaddr_in server_addr;     // server address
  char send_buffer[BUFFER_SIZE] = {0}; // client -> server message buffer
  char recv_buffer[BUFFER_SIZE] = {0}; // server -> client message buffer

  // create socket
  client_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (client_fd < 0) {
    perror("Socket creation failed");
    exit(EXIT_FAILURE);
  }

  // set up the address of the server running on this machine
  memset(&server_addr, 0, sizeof(server_addr));
  server_addr.sin_family      = AF_INET;
  server_addr.sin_port        = htons(12345);
  server_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  // connect to server
  if (connect(client_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
    perror("Connection failed");
    close(client_fd);
    exit(EXIT_FAILURE);
  }

  printf("Enter message > "); // initial (guided) prompt
  fflush(stdout);

  while (1) {
    // select modifies the timeout, so it must be reset before every call
    struct timeval tv = {0, 100000}; // 100ms sample period

    // select can also be used to handle streams!
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    FD_SET(client_fd, &fds);
    int max_fd = (client_fd > STDIN_FILENO ? client_fd : STDIN_FILENO) + 1;

    int ready = select(max_fd, &fds, NULL, NULL, &tv);
    if (ready < 0) {
      perror("Select failed");
      break;
    }

    if (ready > 0) {
      // handle user input
      if (FD_ISSET(STDIN_FILENO, &fds)) {
        if (fgets(send_buffer, sizeof(send_buffer), stdin)) {
          size_t len = strlen(send_buffer);
          if (len > 0 && send_buffer[len - 1] == '\n') {
            send_buffer[len - 1] = '\0';
            len                  = strlen(send_buffer);
          }
          printf("> [You]: %s\n> ", send_buffer);
          fflush(stdout);

          size_t sent = 0;
          while (sent < len) {
            ssize_t n = write(client_fd, send_buffer + sent, len - sent);
            if (n <= 0) {
              perror("Write failed");
              close(client_fd);
              exit(EXIT_FAILURE);
            }
            sent += (size_t)n;
          }

          send_buffer[0] = '\0'; // needed to print correctly the current input after a server msg
        } else {
          break;
        }
      }

      // handle server messages
      if (FD_ISSET(client_fd, &fds)) {
        ssize_t n = read(client_fd, recv_buffer, sizeof(recv_buffer) - 1);
        if (n < 0) {
          perror("Read failed");
          break;
        }
        if (n == 0) {
          printf("\nServer disconnected\n");
          break;
        }
        recv_buffer[n] = '\0';

        // note: this print is janky, it displays the current content improperly
        //       if you try to erase anything that was in the send_buffer before
        printf("%s\n> %s", recv_buffer, send_buffer);
        fflush(stdout);
      }
    }
  }

  close(client_fd);
  return 0;
}
