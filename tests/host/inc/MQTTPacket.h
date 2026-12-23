/* Ersatz fuer die MQTT-Bibliothek, nur fuer test_mqtt.c: ein Paket ist hier einfach Text */
#pragma once
enum { CONNACK = 2, PUBLISH = 3 };
typedef struct { char *cstring; struct { int len; char *data; } lenstring; } MQTTString;
#define MQTTString_initializer { 0, { 0, 0 } }
typedef struct {
	int MQTTVersion, keepAliveInterval, cleansession, willFlag;
	MQTTString clientID, username, password;
	struct { MQTTString topicName, message; int retained; } will;
} MQTTPacket_connectData;
#define MQTTPacket_connectData_initializer { 0 }
int MQTTSerialize_publish(unsigned char *b, int size, int dup, int qos, int retain, unsigned short id, MQTTString t, unsigned char *p, int len);
int MQTTSerialize_connect(unsigned char *b, int size, MQTTPacket_connectData *d);
int MQTTSerialize_pingreq(unsigned char *b, int size);
int MQTTSerialize_subscribe(unsigned char *b, int size, int dup, unsigned short id, int n, MQTTString *t, int *qos);
int MQTTPacket_read(unsigned char *b, int size, int (*get)(unsigned char *, int));
int MQTTDeserialize_connack(unsigned char *sp, unsigned char *rc, unsigned char *b, int len);
int MQTTDeserialize_publish(unsigned char *dup, int *qos, unsigned char *ret, unsigned short *id, MQTTString *t, unsigned char **p, int *len, unsigned char *b, int size);
