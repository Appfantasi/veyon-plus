cmake_minimum_required(VERSION 3.24)
project(LANChat VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Widgets Sql)

add_library(lanchat-core
    src/common/ChatPolicy.cpp
    src/common/ChatPolicy.h
    src/common/ChatMessage.cpp
    src/common/ChatMessage.h
    src/server/ChatRouter.cpp
    src/server/ChatRouter.h
    src/server/ChatGroupStore.cpp
    src/server/ChatGroupStore.h
    src/server/ChatPolicyStore.cpp
    src/server/ChatPolicyStore.h
    src/server/ChatAccountStore.cpp
    src/server/ChatAccountStore.h
    src/server/ChatNetworkServer.cpp
    src/server/ChatNetworkServer.h
    src/client/ChatClient.cpp
    src/client/ChatClient.h
)
target_link_libraries(lanchat-core PUBLIC Qt6::Core Qt6::Network Qt6::Sql)
target_include_directories(lanchat-core PUBLIC src)

add_executable(lan-chat-client WIN32
    src/client/main.cpp
    src/client/MainWindow.cpp
    src/client/MainWindow.h
)
target_link_libraries(lan-chat-client PRIVATE lanchat-core Qt6::Widgets)

add_executable(lan-chat-server
    src/server/main.cpp
)
target_link_libraries(lan-chat-server PRIVATE lanchat-core Qt6::Core Qt6::Network)

option(LANCHAT_BUILD_TESTS "Build LAN Chat unit tests" ON)
if(LANCHAT_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

    add_executable(tst_chatpolicy tests/tst_chatpolicy.cpp)
    target_link_libraries(tst_chatpolicy PRIVATE lanchat-core Qt6::Test)
    add_test(NAME chatpolicy COMMAND tst_chatpolicy)

    add_executable(tst_chatrouter tests/tst_chatrouter.cpp)
    target_link_libraries(tst_chatrouter PRIVATE lanchat-core Qt6::Test)
    add_test(NAME chatrouter COMMAND tst_chatrouter)

    add_executable(tst_chatgroups tests/tst_chatgroups.cpp)
    target_link_libraries(tst_chatgroups PRIVATE lanchat-core Qt6::Test)
    add_test(NAME chatgroups COMMAND tst_chatgroups)

    add_executable(tst_chataccounts tests/tst_chataccounts.cpp)
    target_link_libraries(tst_chataccounts PRIVATE lanchat-core Qt6::Test)
    add_test(NAME chataccounts COMMAND tst_chataccounts)

    add_executable(tst_chatpolicystore tests/tst_chatpolicystore.cpp)
    target_link_libraries(tst_chatpolicystore PRIVATE lanchat-core Qt6::Test Qt6::Sql)
    add_test(NAME chatpolicystore COMMAND tst_chatpolicystore)
endif()

# The reusable core stays independent from the desktop UI; the client owns its Qt Widgets window.
