/*
 * mqtt_agent.h
 *
 *  Created on: 3 Ağu 2026
 *      Author: busra.ayar
 */

#ifndef SRC_TASKS_MQTT_MQTT_AGENT_H_
#define SRC_TASKS_MQTT_MQTT_AGENT_H_

void vMQTTTask( void * pvParameters );
void vTCPInitializeTask( TaskAppQueues_s* pTaskQueues );

#endif /* SRC_TASKS_MQTT_MQTT_AGENT_H_ */
