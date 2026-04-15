#include "node.hpp"
#include <iostream>    

namespace commframe {

Node::Node(NodeId id, std::string name)
    : id_(id), name_(std::move(name)) {

        std::cout<<"Node Is Construced id -> "<<id_<<" name -> "<<name_ <<std::endl;
    }

Node::~Node() { stop(); }

void Node::add_transport(std::shared_ptr<ITransport> t) {
    broker_.add_transport(std::move(t));
}

Error Node::start( MmapConfig cfg) { return broker_.start(cfg); }
Error Node::stop()  { return broker_.stop();  }

int  Node::transport_count(){
    return broker_.transport_count();
}

// ─────────────────────────────────────────────
Error Node::publish(TopicId topic, const void* data, size_t len,
                    NodeId dst, Priority prio, TransportKind tk) {
    Message m = Message::make(id_, dst, topic, data, len, prio);
    m.header.transport = static_cast<uint8_t>(tk);
    return broker_.publish(std::move(m));
}

Error Node::publish(TopicId topic, const std::string& text,
                    NodeId dst, Priority prio, TransportKind tk) {
    return publish(topic, text.data(), text.size(), dst, prio, tk);
}

Error Node::publish(Message msg) {
    msg.header.src_node = id_;
    return broker_.publish(std::move(msg));
}

// ─────────────────────────────────────────────
uint32_t Node::subscribe(TopicId topic, MessageCallback cb) {
    return broker_.subscribe(topic, std::move(cb));
}

void Node::unsubscribe(uint32_t sub_id) {
    broker_.unsubscribe(sub_id);
}

} // namespace commframe
