#include <stdio.h> // printf
#include <stdlib.h> // exit, strtol
#include <string.h> // memcpy
#include <sys/socket.h> // socket(), bind(), etc.
#include <netinet/in.h> // sockaddr_in struct
#include <errno.h> // errno for strtol()
#include <unistd.h> // fork()
#include <sys/wait.h> // waipid()


#define CONN_QUEUE 5
#define MAX_LENGTH 100000
/*
 * make a socket: setup address and bind
 * socket begins listening for clients
 * before loop starts, reap children process
 * spin a child process for every new client
 * in the child, handle the client and close the listening socket
 * in the parent, close the connectionSocket
 */



void error(char *msg);
struct sockaddr_in setupAddressStruct(int portNumber);
void handleClient(int connectionSocket);
int receiveNBytes(int connectionSocket, char *buffer, uint32_t length);
int receiveLength(int connectionSocket, uint32_t *lenHostOrder);

void error(char *msg) {
    perror(msg);
    exit(EXIT_FAILURE);
}

struct sockaddr_in setupAddressStruct(int portNumber) {
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(portNumber),
        .sin_addr = htonl(INADDR_ANY)
    };
    return address;
}

int receiveLength(int connectionSocket, uint32_t *lenHostOrder) {
    uint32_t lenNetOrder;
    char *ptr = (char *)&lenNetOrder;
    size_t totalBytes = sizeof(lenHostOrder); // 4 bytes
    size_t receivedBytes = 0;

    // in a loop, until you get all the bytes, continue to recv
    while (receivedBytes < totalBytes) {
        // received in network order
        ssize_t bytes = recv(connectionSocket,ptr + receivedBytes, totalBytes - receivedBytes,0);
        if (bytes < 0) {
            return -1;
        }
        // increment counting
        receivedBytes += bytes;
    }

    // convert network to host and save in host length ptr
    *lenHostOrder = ntohl(lenNetOrder);
    return 0;
}

int receiveNBytes(int connectionSocket, char *buffer, uint32_t length) {
    size_t receivedBytes = 0;
    while (receivedBytes < length) {
        // receive the message into the buffer
        ssize_t bytes = recv(connectionSocket, buffer + receivedBytes, length - receivedBytes, 0);
        if (bytes < 0 ) {
            return -1;
        }
        receivedBytes += bytes;
    }
    return 0;
}

//TODO: sendLength for completeness

int sendNBytes(int connectionSocket, char *buffer, uint32_t length) {
    size_t bytesSent = 0;
    while (bytesSent < length) {
        ssize_t bytes = send(connectionSocket, buffer + bytesSent, length - bytesSent, 0);
        if (bytes < 0) {
            return -1;
        }
        bytesSent += bytes;
    }
    return 0;
}

void handleClient(int connectionSocket) {
    char idWord[8];
    uint32_t *msgLength;
    // receive the id word, "decrypt\0", 8 bytes
    int receiveIdWord = receiveNBytes(connectionSocket, idWord, 8);
    //  -- if wrong id word, send "r"
    if ((receiveIdWord == -1 ) || (memcmp(idWord, "decrypt", 8) != 0 )) {
        sendNBytes(connectionSocket, "r", 1);
        error("error reading id word");
    }
    //  -- if correct id word, send "a" and accept()
    sendNBytes(connectionSocket, "a", 1);

    // receive length of message, check ag. max length
    int receivedMsgLength = receiveLength(connectionSocket, msgLength);
    if ((receivedMsgLength == -1) || *msgLength > MAX_LENGTH) {
        error("error receiving cipher length");
    }
    // set up buffer for cipher
    char *cipher = calloc(sizeof(char), *msgLength);
    if (cipher == NULL) {
        error("calloc for cipher failed");
    }

    // receive cipher
    int receiveCipher = receiveNBytes(connectionSocket, cipher, *msgLength);
    if (receiveCipher == -1) {
        free(cipher);
        error("error receiving cipher ");
    }

    // set up buffer for key
    char *key = calloc(sizeof(char), *msgLength);
    if (key == NULL) {
        error("calloc for key failed");
    }
    // receive key
    int receiveKey = receiveNBytes(connectionSocket, key, *msgLength);
    if (receiveKey == -1) {
        free(cipher);
        free(key);
        error("error receiving key");
    }

    // set up buffer for plaintext
    char *plaintext = calloc(sizeof(char), *msgLength);
    if (plaintext == NULL) {
        free(cipher);
        free(key);
        error("calloc for plaintext failed");
    }

    // decrypt message

    // send plaintext
    int sendPlaintext = sendNBytes(connectionSocket, plaintext, *msgLength);
    if (sendPlaintext == -1) {
        free(plaintext);
        free(cipher);
        free(key);
        error("error sending plaintext ");
    }

    // free memory and close connection
    free(plaintext);
    free(cipher);
    free(key);
    close(connectionSocket);

}



int main(int argc, char **argv) {
    int listenSocket, connectionSocket, portNumber;
    struct sockaddr_in myAddress, clientAddress;
    socklen_t sizeOfClientInfo = sizeof(struct sockaddr_in);
    long parsed;
    char *end;

    // check arguments
    if (argc < 2) {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    // make a listening socket fd
    listenSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSocket < 0) {
        error("dec_server: error opening socket");
    }
    // set up the socket address
    // a. strtol for the port number input
    errno = 0;
    parsed = strtol(argv[1], &end, 10);
    // checks: if no numbers, nums and other symbols, errno == ERANGE, < 1 > 65535
    if (end == argv[1] || end != '\0' || errno == ERANGE || parsed < 1 || parsed > 65535) {
        error("Invalid port\n");
    }
    portNumber = (int) parsed;
    myAddress = setupAddressStruct(portNumber);
    // bind the socket
    if (bind(listenSocket, (struct sockaddr *)&myAddress, sizeof(myAddress)) < 0) {
        error("dec_server: error binding\n");

    }
    // listen for a connection
    if (listen(listenSocket, CONN_QUEUE) < 0) {
        error("dec_server: error listening\n");
    }
    // start a loop
    while (1) {
        // reap finished children first
        while (waitpid(-1, NULL, WNOHANG) > 0) {
            // do nothing else
        }
        // accept connection
        connectionSocket = accept(listenSocket, (struct sockaddr *)&clientAddress, &sizeOfClientInfo);
        if (connectionSocket < 0) {
            error("dec_server: error accepting\n");
        }
        // fork a child
        pid_t spawned = -5;
        spawned = fork();
        if (spawned == -1) {
            perror("fork()");
            close(connectionSocket);
            break;
        }else if (spawned == 0) {
            // child: close listen socket, handle client, exit w/ success
            close(listenSocket);
            handleClient(connectionSocket);
            exit(EXIT_SUCCESS);
        }else {
            // parent, close connectionSocket so you can start over
            close(connectionSocket);
        }
    }
}