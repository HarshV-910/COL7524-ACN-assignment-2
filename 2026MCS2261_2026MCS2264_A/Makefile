CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -pthread

COMMON_DIR = src/common
SERVER_DIR = src/server
CLIENT_DIR = src/client
LB_DIR = src/load_balancer
SCHEDULER_DIR = src/scheduler

COMMON_SOURCES = \
	$(COMMON_DIR)/config.cpp \
	$(COMMON_DIR)/protocol.cpp \
	$(COMMON_DIR)/socket_utils.cpp \
	$(COMMON_DIR)/seed_control.cpp

SCHEDULER_SOURCES = \
	$(SCHEDULER_DIR)/scheduler.cpp

SERVER_SOURCES = \
	$(SERVER_DIR)/server_options.cpp \
	$(SERVER_DIR)/request_handler.cpp \
	$(SERVER_DIR)/server.cpp

all: server client

server:
	$(CXX) $(CXXFLAGS) \
	-I$(COMMON_DIR) \
	-I$(SCHEDULER_DIR) \
	$(COMMON_SOURCES) \
	$(SCHEDULER_SOURCES) \
	$(SERVER_SOURCES) \
	-o server

client:
	$(CXX) $(CXXFLAGS) \
	-I$(COMMON_DIR) \
	$(COMMON_DIR)/config.cpp \
	$(COMMON_DIR)/protocol.cpp \
	$(COMMON_DIR)/socket_utils.cpp \
	$(COMMON_DIR)/seed_control.cpp \
	$(CLIENT_DIR)/client.cpp \
	-o client

clean:
	rm -f server client load_balancer
	rm -f config_test protocol_test
	rm -f socket_server_test socket_client_test

.PHONY: all clean server client