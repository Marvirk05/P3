// Maximum amount of time (in ms) between sending packets (if there are packets in the buffer)
#define MAX_TIME_BEFORE_SEND 2000

class DeviceToServerComms
{
private:
    unsigned long _time_of_last_send = 0;
public:
    /// @brief Function to get how long since last send operation in ms
    /// @return Time since last send in ms
    unsigned long get_time_since_last_send();

    void begin();

    bool send();
    
};

