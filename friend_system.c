#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #include <winsock2.h>
    #pragma comment(lib, "ws2_32.lib")
    typedef int socklen_t;
#else
    #include <unistd.h>
    #include <arpa/inet.h>
    #include <sys/socket.h>
    #define closesocket close
#endif

#define PORT 8080
#define MAX_USERS 50
#define NAME_LEN 30
#define USERS_FILE "users.txt"
#define FRIENDS_FILE "friends.txt"

// --- DSA DATA STRUCTURES ---
char users[MAX_USERS][NAME_LEN];      // 1D Array of Strings (Vertices)
int adjMatrix[MAX_USERS][MAX_USERS];  // 2D Adjacency Matrix (Undirected Graph)
int userCount = 0;

// --- HELPER & FILE HANDLING FUNCTIONS ---
int findUserIndex(const char *name) {
    for (int i = 0; i < userCount; i++) { 
        if (strcasecmp(users[i], name) == 0) return i;
    }
    return -1;
}

void saveUserToFile(const char *name) {
    FILE *f = fopen(USERS_FILE, "a");
    if (f) { fprintf(f, "%s\n", name); fclose(f); }
}

void saveFriendshipToFile(const char *u1, const char *u2) {
    FILE *f = fopen(FRIENDS_FILE, "a");
    if (f) { fprintf(f, "%s %s\n", u1, u2); fclose(f); }
}

const char* addUser(const char *name, int fromFile) {
    if (strlen(name) == 0) return "Name cannot be empty.";
    if (userCount >= MAX_USERS) return "Network is full.";
    if (findUserIndex(name) != -1) return "User already exists.";

    strncpy(users[userCount], name, NAME_LEN - 1);
    users[userCount][NAME_LEN - 1] = '\0';
    for (int i = 0; i <= userCount; i++) {
        adjMatrix[userCount][i] = 0;
        adjMatrix[i][userCount] = 0;
    }
    userCount++;
    if (!fromFile) saveUserToFile(name);
    return "User added.";
}

const char* addFriendship(const char *u1, const char *u2, int fromFile) {
    int i1 = findUserIndex(u1), i2 = findUserIndex(u2);
    if (i1 == -1 || i2 == -1) return "One or both users not found.";
    if (i1 == i2) return "Cannot connect a user to themselves.";
    if (adjMatrix[i1][i2] == 1) return "They are already friends.";

    adjMatrix[i1][i2] = 1;
    adjMatrix[i2][i1] = 1;
    if (!fromFile) saveFriendshipToFile(users[i1], users[i2]);
    return "Friends connected.";
}

void loadData() {
    FILE *uf = fopen(USERS_FILE, "r");
    char n1[NAME_LEN], n2[NAME_LEN];
    if (uf) {
        while (fscanf(uf, "%29s", n1) == 1) addUser(n1, 1);
        fclose(uf);
    }
    FILE *ff = fopen(FRIENDS_FILE, "r");
    if (ff) {
        while (fscanf(ff, "%29s %29s", n1, n2) == 2) addFriendship(n1, n2, 1);
        fclose(ff);
    }
}

void getParam(const char *query, const char *key, char *out, int maxLen) {
    out[0] = '\0';
    char search[64];
    snprintf(search, sizeof(search), "%s=", key);
    const char *pos = strstr(query, search);
    if (!pos) return;
    pos += strlen(search);
    int i = 0;
    while (pos[i] && pos[i] != '&' && pos[i] != ' ' && i < maxLen - 1) {
        out[i] = (pos[i] == '+') ? '_' : pos[i];
        i++;
    }
    out[i] = '\0';
}

// --- SERVE EXTERNAL index.html FILE ---
void serveHtmlFile(int client) {
    FILE *f = fopen("index.html", "rb");
    if (!f) {
        const char *err = "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\n\r\nindex.html not found in project folder.";
        send(client, err, strlen(err), 0);
        return;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    rewind(f);

    char *content = (char*)malloc(fsize + 1);
    fread(content, 1, fsize, f);
    content[fsize] = '\0';
    fclose(f);

    char header[256];
    int hlen = snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\nContent-Length: %ld\r\nConnection: close\r\n\r\n",
        fsize);
    send(client, header, hlen, 0);
    send(client, content, fsize, 0);
    free(content);
}

// --- SEND JSON RESPONSE FOR GRAPH & SUGGESTIONS ---
void sendJsonResponse(int client, const char *statusMsg, const char *suggestTarget) {
    char json[32768];
    int offset = 0;

    offset += snprintf(json + offset, sizeof(json) - offset,
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n"
        "{\"message\":\"%s\",\"users\":[", statusMsg ? statusMsg : "");

    // Serialize Users Array & Adjacency Matrix Friends
    for (int i = 0; i < userCount; i++) {
        offset += snprintf(json + offset, sizeof(json) - offset, "%s{\"name\":\"%s\",\"friends\":[",
            i > 0 ? "," : "", users[i]);
        int firstFriend = 1;
        for (int j = 0; j < userCount; j++) {
            if (adjMatrix[i][j] == 1) {
                offset += snprintf(json + offset, sizeof(json) - offset, "%s\"%s\"",
                    firstFriend ? "" : ",", users[j]);
                firstFriend = 0;
            }
        }
        offset += snprintf(json + offset, sizeof(json) - offset, "]}");
    }

    // 2-Hop Graph Traversal for Friend Suggestions
    offset += snprintf(json + offset, sizeof(json) - offset, "],\"suggestions\":[");
    if (suggestTarget && strlen(suggestTarget) > 0) {
        int target = findUserIndex(suggestTarget);
        if (target != -1) {
            int mutual[MAX_USERS] = {0};
            for (int f = 0; f < userCount; f++) {
                if (adjMatrix[target][f] == 1) {
                    for (int fof = 0; fof < userCount; fof++) {
                        if (fof != target && adjMatrix[f][fof] == 1 && adjMatrix[target][fof] == 0) {
                            mutual[fof]++;
                        }
                    }
                }
            }
            int firstSug = 1;
            for (int i = 0; i < userCount; i++) {
                if (mutual[i] > 0) {
                    offset += snprintf(json + offset, sizeof(json) - offset,
                        "%s{\"name\":\"%s\",\"mutual\":%d}",
                        firstSug ? "" : ",", users[i], mutual[i]);
                    firstSug = 0;
                }
            }
        }
    }
    offset += snprintf(json + offset, sizeof(json) - offset, "]}");
    send(client, json, offset, 0);
}

int main() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    loadData();

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        printf("Port %d is busy. Close any previous run and try again.\n", PORT);
        return 1;
    }
    listen(server_fd, 5);
    printf("Server running at http://localhost:%d\n", PORT);

    #ifdef _WIN32
        system("start http://localhost:8080");
    #elif __APPLE__
        system("open http://localhost:8080");
    #else
        system("xdg-open http://localhost:8080");
    #endif

    while (1) {
        int client = accept(server_fd, NULL, NULL);
        if (client < 0) continue;

        char req[2048] = {0};
        recv(client, req, sizeof(req) - 1, 0);

        char n1[NAME_LEN] = {0}, n2[NAME_LEN] = {0};
        if (strncmp(req, "GET /api/data", 13) == 0) {
            sendJsonResponse(client, "", "");
        } else if (strncmp(req, "GET /api/add?", 13) == 0) {
            getParam(req, "name", n1, NAME_LEN);
            sendJsonResponse(client, addUser(n1, 0), "");
        } else if (strncmp(req, "GET /api/connect?", 17) == 0) {
            getParam(req, "u1", n1, NAME_LEN);
            getParam(req, "u2", n2, NAME_LEN);
            sendJsonResponse(client, addFriendship(n1, n2, 0), "");
        } else if (strncmp(req, "GET /api/suggest?", 17) == 0) {
            getParam(req, "user", n1, NAME_LEN);
            sendJsonResponse(client, "", n1);
        } else {
            serveHtmlFile(client);
        }
        closesocket(client);
    }
    return 0;
}