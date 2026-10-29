add_unity_test(NAME CHANNEL_Test TARGET test_channel
    SOURCES
        test_channel.c
        ${REPO_ROOT}/platform/drivers/comm/Channel/Channel.c
    INCLUDES ${REPO_ROOT}/platform/drivers/comm/Channel
)
