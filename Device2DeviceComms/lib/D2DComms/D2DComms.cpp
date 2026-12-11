// Device to Device communication
#include <Arduino.h>
#include "D2DComms.h"

// honestly would probably have been better if i just used void* instead of uint8_t*

static std::atomic<uint32_t> pending_seq;
static std::atomic<bool>  sendDone = false, sendOk = false;

//////////////////////////////////////////////////////////////////////////// INITIALIZATION ////////////////////////////////////////////////////////////////////////////

bool DeviceToDeviceComms::begin(uint8_t queue_capacity) {
    Serial.setTxTimeoutMs(0); // necessary to not cause issues with sending/receiving stuff (im printing in callbacks)

    Serial.println("Only one DeviceToDeviceComms object should exist, if this message is repeated there are multiple");
    if (!WiFi.STA.started()) {
        Serial.println("WiFi has not been initiated!");
        while (true) {
            Serial.println("WiFi has not been initiated!");
            delay(1000);
        }
    }

    seq = esp_random(); // on reboot measurements being discarded is less likely

    pinMode(LED_PIN, OUTPUT);

    WiFi.macAddress(_this_mac);

    rxACKEDQueue = xQueueCreate(queue_capacity, sizeof(RxItem));
    if (rxACKEDQueue == NULL) { // if queue cant be created
        Serial.println("ERROR: could not create rxACKEDQueue (out of heap)");
        while (1) { digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100); }
    }

    if (esp_now_init() != ESP_OK) { Serial.println("esp_now_init failed"); while (true) delay(1000); }
    esp_now_register_send_cb(onSent);
    esp_now_register_recv_cb(onRecv);

    return true;
}
 
//////////////////////////////////////////////////////////////////////////// REGISTRATION ////////////////////////////////////////////////////////////////////////////

bool DeviceToDeviceComms::is_registered(const uint8_t mac[6]) {
    return esp_now_is_peer_exist(mac);
}

bool DeviceToDeviceComms::register_device(const uint8_t *mac, bool freeze_on_fail) {
    if (is_registered(mac)) {Serial.print("Trying to register already existing peer: "); print_mac(mac); return true;} // if device already exists (lets pretend nothing went wrong and return true)
    if (_devices_connected >= MAX_DEVICES) { Serial.print("Too many devices, failed to register: "); print_mac(mac); return false; } // if we have too many devices
    esp_now_peer_info_t peer = {};
    peer.channel = 0;                 // 0 = use the current channel
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    memcpy(peer.peer_addr, mac, 6);
    esp_err_t error_code = esp_now_add_peer(&peer);
    if (error_code != ESP_OK) { 
        Serial.printf("add_peer failed! with error: %s \nFor mac: ", esp_err_to_name(error_code));
        print_mac(mac);
        if (freeze_on_fail) {
            while (true) delay(1000); 
        }
        return false;
    } else {
        _devices_connected += 1;
        return true;
    }
}

//////////////////////////////////////////////////////////////////////////// SEND/RECEIVE ////////////////////////////////////////////////////////////////////////////

bool DeviceToDeviceComms::recv(RxItem* output_item) {
    RxItem it;
    if (xQueueReceive(rxACKEDQueue, &it, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdTRUE) {
        Serial.println("Received:");
        print_packet((const MeasurementPacket&)(*it.data));
        memcpy(output_item,&it, sizeof(RxItem));
        return true;
    } else {
        memset(output_item, 0, sizeof(RxItem)); // zero out memory if failed to retrieve data
        return false;
    }
}

bool DeviceToDeviceComms::recv_ack(const uint32_t seq, const uint8_t* orig_src, const uint8_t* from_mac, const uint32_t timeout) {
    uint32_t start_time = millis();
    ACK_info info;
    info.seq = seq;
    memcpy(info.ack_origin, from_mac, 6); // we expect the ack from from_mac
    memcpy(info.orig_src, orig_src, 6);
    do { // need it to at least run once even if timeout is set to zero.
        if (ACK_array.contains((uint8_t*)&info)) {
            return true;
        }
        delay(timeout/5);
    } while (millis()-start_time < timeout);
    return false;
}

bool DeviceToDeviceComms::send_to(const Measurement& p, const uint8_t* receiverMac) {
    MeasurementPacket packet;
    create_measurement_packet(p, 1, packet);
    return send_to(packet, get_length_measurement_packet(packet), receiverMac);
}

// void DeviceToDeviceComms::send_to(std::initializer_list<Measurement> list, const uint8_t* mac) {
//     for (size_t i = 0; i < list.size(); i++) {
//         MeasurementPacket packet;
//         create_measurement_packet(list.begin()[i], 1, packet);
//         send_to(packet, get_length_measurement_packet(packet), mac);
//     }
//     return;
// }

// // the main one that should be used (nah plans have changed)
// bool DeviceToDeviceComms::send_to(const Measurement* payloads, const size_t count, const uint8_t* mac) {
//     //////// Error detection ////////

//     // If we are sending no payloads
//     if(count == 0) {return true;} // lets say nothing went wrong
//     // if we are trying to send to self
//     if(memcmp(mac, _this_mac,6) == 0 ) {Serial.println("Warning: Attempted to send message to self, cancelled operation."); return true;} // lets say nothing went wrong
//     // checking if device is registered
//     if (!is_registered(mac)) {
//         Serial.print("Mac has not been registered before: "); print_mac(mac);
//         Serial.println("Automatically registering mac and proceeding"); register_device(mac, true); // in hindsight automatic registering seems like a really bad idea
//     }

//     //////// the actual sending ////////

//     // divide data into packets with a maximum amount of payloads per packet specified by MAX_PAYLOADS_PER_PACKET
//     for (size_t offset = 0; offset < count; offset += MAX_MEASUREMENTS_PER_PACKET) {
//         size_t measurements_sent_this_frame = min(count - offset, MAX_MEASUREMENTS_PER_PACKET);

//         // packet construction
//         MeasurementPacket packet;
//         packet.header.packet_type = MEASUREMENTS;
//         packet.header.send_towards_server = true;
//         packet.header.seq = seq++; // causes issues if the sending fails
//         memcpy(packet.header.original_src,_this_mac,6);
//         packet.aux_info.measurement_count = measurements_sent_this_frame;
//         memcpy(packet.measurements, payloads+offset, measurements_sent_this_frame * sizeof(Measurement));

//         // sending packet
//         if (!send_to(packet, get_length_measurement_packet(packet), mac)) {
//             return false; // stop at first failure and return false
//         }
//     }
//     return true; // all packets were sent successfully
// }

bool DeviceToDeviceComms::send_to(const MeasurementPacket& packet, int packet_length, const uint8_t* mac) {
    if(memcmp(mac, _this_mac,6) == 0 ) {Serial.println("Warning: Attempted to send message to self, cancelled operation."); return true;} // lets say nothing went wrong
    // checking if device is registered
    if (!is_registered(mac)) {
        Serial.print("Mac has not been registered before: "); print_mac(mac); return false;
        // Serial.println("Automatically registering mac and proceeding"); register_device(mac, true); // in hindsight automatic registering seems like a really bad idea
    }

    Serial.println("Sending:");
    print_packet(packet);

    // sending packet
    if (!send_raw((const uint8_t *)&packet, packet_length, mac)) {
        return false; // stop if receiving device didnt radio ack (not same as software ack).
    }
    if (!recv_ack(packet.header.seq, packet.header.original_src, mac, TIMEOUT_RECV_ACK_MS)) {
        return false; // packet was not ACKed in time
    }
    return true;
}

bool DeviceToDeviceComms::send_raw(const uint8_t* data, size_t len, const uint8_t* mac, uint32_t timeout) {
    if (len > ESP_NOW_MAX_DATA_LEN) {Serial.printf("Trying to send too large packet: %u\n", len); return false;}
    std::lock_guard<std::mutex> lock(sending_lock);
    pending_seq = ((const PacketHeader*)data)->seq; // attempt to remove race condition with ACK packets should never happen tho
    sendDone = false;
    sendOk = false;
    esp_err_t err = esp_now_send(mac, data, len);
    if (err != ESP_OK) {
        Serial.printf("esp_now_send failed with error: %s\n", esp_err_to_name(err));
        return false;
    }
    uint32_t start = millis();
    while (!sendDone && millis() - start < timeout) delay(1);
    Serial.printf("%u Bytes %s\n", len, sendOk ? "acked" : "NOT acked");
    return sendDone && sendOk;
}

//////////////////////////////////////////////////////////////////////////// CALLBACKS ////////////////////////////////////////////////////////////////////////////

constexpr size_t MAC_HEADER_LEN = 24;
constexpr size_t ESPNOW_WRAPPER_LEN=  15;
constexpr size_t ESPNOW_PAYLOAD_OFFSET = MAC_HEADER_LEN + ESPNOW_WRAPPER_LEN;
// lowkey unnecessary due to application level checks, however fails faster if other device isnt available, so im keeping it.
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
    //hex_dump((uint8_t*)info->data, 39+sizeof(MeasurementPacket));
    if (!info || !info->data) {Serial.println("ERROR: issues with 'wifi_tx_info_t* info', pointer is null"); return;}
    if (info->data_len < sizeof(PacketHeader)) {Serial.println("ERROR: issues with 'wifi_tx_info_t* info', data length does not match minimum size"); return;}
    uint8_t* payload_ptr = &(info->data[ESPNOW_PAYLOAD_OFFSET]);
    PacketHeader* hdr = (PacketHeader *)payload_ptr;
    if (hdr->packet_type==ACK) {return;}
    if (hdr->seq != pending_seq) return; // honestly dont think this changes anything but just in case


    sendOk = (status == ESP_NOW_SEND_SUCCESS);
    sendDone = true;
}

void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    if (len < (int)sizeof(PacketHeader) || len > (int)sizeof(RxItem::data)) {Serial.printf("Invalid length received: %d\n", len); return;} // some fail checks that ensure packet received is between minimum and maximum length

    const PacketHeader* hdr = (const PacketHeader*)data;

    RxItem item = {};
    memcpy(item.src_mac, info->src_addr, 6);
    item.rssi = info->rx_ctrl->rssi;
    memcpy(&item.data, data, len);
    if (hdr->packet_type == MEASUREMENTS) {
        const MeasurementPacket* measurement_packet = (const MeasurementPacket*)data;
        if (!validate_measurement_packet( *measurement_packet, len)) {Serial.println("Received packet couldnt be validated"); return;}
    } else if (hdr->packet_type == ACK) {
        if(len < sizeof(ACKPacket)) {Serial.println("Received invalid ACK packet."); return;} // ACK Packet is invalid
        // convert data to known struct
        const ACKPacket* ack_packet = (const ACKPacket*)data;

        // create struct for necessary ack info
        ACK_info ack_info;
        ack_info.seq = ack_packet->seq;
        memcpy(ack_info.ack_origin, info->src_addr, 6); //the src_addr is the one who sent the ack so this matches.
        memcpy(ack_info.orig_src,hdr->original_src, 6);

        // save necessary ack info in array
        DeviceToDeviceComms::ACK_array.write((uint8_t*)&ack_info);

        // debug print
        Serial.printf("Received ACK for packet_seq: %lu\n", ack_packet->seq);
        return;
    } else {
        Serial.print("Payload received is of unknown format: ");
        for(int i = 0; i < len; i++) {Serial.print(data[i], HEX); Serial.print(' ');} 
        Serial.print('\n');
        return; // not gonna allow unknown format, if another format is needed then add it.
    }

    packet_info pack_info;
    memcpy(pack_info.packet_origin, hdr->original_src, 6); // we distinguish based on original source and seq so that if A and B both have seq=10 and B sends both to C, C doesnt see it as duplicate.
    pack_info.seq = hdr->seq;

    std::lock_guard<std::mutex> lock(DeviceToDeviceComms::recv_lock); // should make it so that duplicates are always removed.
    if (!DeviceToDeviceComms::accepting_measurements) return;
    if (DeviceToDeviceComms::recv_packet_array.contains((uint8_t*)&pack_info)) {send_ack_nonblocking(hdr->seq, hdr->original_src, info->src_addr); return;} // slight dedupplication, its a race condition whether this triggers if packets are sent in quick succession.
    
    if (xQueueSend(DeviceToDeviceComms::rxACKEDQueue, &item, 0) == pdTRUE) { // should only fail if queue is full however we cant ACK a dropped packet
        DeviceToDeviceComms::recv_packet_array.write((uint8_t*)&pack_info); // we only save as received once it has been successfully added to queue
        send_ack_nonblocking(hdr->seq, hdr->original_src, info->src_addr); // ack automatically after received and successfully queued
    }
}

//////////////////////////////////////////////////////////////////////////// Extra function ////////////////////////////////////////////////////////////////////////////

uint8_t DeviceToDeviceComms::get_amount_devices_connect() {
    return _devices_connected;
}

size_t DeviceToDeviceComms::messages_waiting() {
    return uxQueueMessagesWaiting(rxACKEDQueue);
}

bool DeviceToDeviceComms::has_message() {
    return uxQueueMessagesWaiting(rxACKEDQueue) > 0;
}

void print_mac(const uint8_t *mac, bool line_end) {
    Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X", mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    if (line_end) {Serial.print('\n');}
}

void print_peak(const Peak &p) {
    Serial.printf("{frequency: %f Hz, amplitude: %f g}", p.freq, p.amp);
}

void print_measurement(const Measurement &p) {
    Serial.printf("(time: %10lu, peaks: ", p.time);
    for(int i = 0; i < PEAKS_PER_MEASUREMENT; i++) {
        print_peak(p.peaks[i]); 
    }
    Serial.printf(", battery_percent: %u, device_nr: %u)",  p.battery_percent, p.device_nr);
}

void print_packet(const MeasurementPacket &p) {
    Serial.printf("\torig_src=%02X:%02X:%02X:%02X:%02X:%02X\n\tmeasurement_count=%u\n\tsend_towards_server=%d\n\tpacket_sequence=%lu\n\tMeasurements:", 
        p.header.original_src[0],p.header.original_src[1],p.header.original_src[2], p.header.original_src[3],p.header.original_src[4],p.header.original_src[5], 
        p.aux_info.measurement_count, p.header.send_towards_server, p.header.seq
    );
    for(int i = 0; i < p.aux_info.measurement_count; i++) {
        Serial.print("\n\t\t");
        print_measurement(p.measurements[i]);
    }
    Serial.print('\n');
}

bool validate_measurement_packet(const MeasurementPacket& packet, const int len) {
    if (len < PACKET_MIN_LEN) {Serial.printf("Packet too small. Has length: %u\n", len); return false;}
    if (packet.aux_info.measurement_count < 1) {Serial.print("Measurement packet must have more than zero measurements\n"); return false;}
    if (packet.header.packet_type != MEASUREMENTS) {Serial.printf("Invalid packet_type: %u\n", packet.header.packet_type); return false;}
    if ((len-PACKET_MIN_LEN)%sizeof(Measurement) != 0) {Serial.printf("Invalid packet length: %u\n", len); return false;}
    if (packet.aux_info.measurement_count > MAX_MEASUREMENTS_PER_PACKET) {Serial.printf("More measurements than possible: %u\n", packet.aux_info.measurement_count); return false;}
    if ((len - PACKET_MIN_LEN) / sizeof(Measurement) != packet.aux_info.measurement_count) {Serial.printf("Measurement packet length (%u) doesnt match length from measurement count (%u*%u+%i=%i)\n", len, packet.aux_info.measurement_count, sizeof(Measurement), PACKET_MIN_LEN, packet.aux_info.measurement_count*sizeof(Measurement)+PACKET_MIN_LEN); return false;}
    if (!esp_now_is_peer_exist(packet.header.original_src)) {Serial.print("Packet source not recognized: "); print_mac(packet.header.original_src); return false;}
    return true;
}

const uint8_t* DeviceToDeviceComms::get_this_mac() {
    return _this_mac;
}

void send_ack_nonblocking(uint32_t acked_seq, const uint8_t* acked_original_src, const uint8_t* dst) {
    // if (!esp_now_is_peer_exist(dst)) {DeviceToDeviceComms::register_device(dst, false);} // seems like a bad idea to automatically register

    ACKPacket ack;
    memcpy(ack.header.original_src, acked_original_src, 6);
    ack.header.packet_type = ACK;
    ack.header.send_towards_server = false;
    ack.header.seq = DeviceToDeviceComms::ack_seq++;
    ack.seq = acked_seq;

    if (esp_now_send(dst, (const uint8_t*)&ack, sizeof(ACKPacket)) != ESP_OK) {
        Serial.println("ACK failed");
    }
}

int get_length_measurement_packet(const MeasurementPacket& p) {
    return p.aux_info.measurement_count * sizeof(Measurement) + HEADER_BYTES + AUX_INFO_BYTES_MEASUREMENTS;
}


bool DeviceToDeviceComms::create_measurement_packet(const Measurement& measurement, size_t measurement_count, MeasurementPacket& output_buffer) { // <------------------ needs checked
    if(measurement_count > MAX_MEASUREMENTS_PER_PACKET) {Serial.println("ERROR: Trying to add more measurements to a measurement packet than physically possible"); return false;}
    if(measurement_count == 0) {Serial.println("ERROR: Trying to make a 0 length packet"); return false;}

    output_buffer.header.packet_type = MEASUREMENTS;
    output_buffer.header.send_towards_server = true;
    output_buffer.header.seq = seq++;
    memcpy(output_buffer.header.original_src,_this_mac,6);
    output_buffer.aux_info.measurement_count = measurement_count;
    memcpy(output_buffer.measurements, &measurement, measurement_count * sizeof(Measurement));

    return true;
}

void create_measurement(const Peak (&peaks)[PEAKS_PER_MEASUREMENT], const uint32_t timestamp, const uint8_t battery_percent, void* output) {
    Measurement* output_ptr = (Measurement*)output;
    memcpy(output_ptr->peaks,peaks,PEAKS_PER_MEASUREMENT*sizeof(peaks));
    output_ptr->time = timestamp;
    output_ptr->device_nr = DeviceToDeviceComms::get_device_nr();
    output_ptr->battery_percent = battery_percent;
}

void DeviceToDeviceComms::set_device_nr(int new_value) {
    device_nr = new_value;
}

int DeviceToDeviceComms::get_device_nr() {
    return device_nr;
}

void hex_dump(const uint8_t* data, const size_t len) {
    for(size_t i = 0; i < len; i++) {
        Serial.printf("%02X", data[i]);
    }
}