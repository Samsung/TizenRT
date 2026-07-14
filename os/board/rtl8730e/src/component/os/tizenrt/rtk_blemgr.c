/******************************************************************
 *
 * Copyright 2026 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 ******************************************************************/
#include <tinyara/config.h>
#include <stdio.h>
#include <debug.h>
#include <net/if.h>
#include <tinyara/lwnl/lwnl.h>
#include <tinyara/net/if/ble.h>
#include <tinyara/ble/ble_manager.h>
#include "rtk_ble_utils.h"
#include "bt_api_config.h"

/* This value is between 5 and 95 */
#define WIFI_TIME_SLOT 56

#define TRBLE_TEST_LOG printf("[TRBLE] %s : %s \n", __FILE__, __FUNCTION__)
#define TRBLE_TEST_INFO printf
#define TRBLE_TEST_ERR printf

int wifi_is_running(unsigned char wlan_idx);

void _reverse_mac(uint8_t *mac, uint8_t *target)
{
	int i;
	int j;
	uint8_t temp;
	if (target != NULL) {
		for (i = 0; i < TRBLE_BD_ADDR_MAX_LEN; i++) {
			target[i] = mac[TRBLE_BD_ADDR_MAX_LEN - (i + 1)];
		}
	} else {
		for (i = 0, j = TRBLE_BD_ADDR_MAX_LEN - 1; i < j; i++, j--) {
			temp = mac[i];
			mac[i] = mac[j];
			mac[j] = temp;
		}
	}
}

static bool _check_mac_empty(uint8_t mac[TRBLE_BD_ADDR_MAX_LEN])
{
	for (int i = 0; i < TRBLE_BD_ADDR_MAX_LEN; i++) {
		if (mac[i] != 0){
			return false;
		}
	}
	return true;
}

/*** Common ***/
trble_result_e trble_netmgr_init(struct bledev *dev, trble_client_init_config *client, trble_server_init_config *server);
trble_result_e trble_netmgr_deinit(struct bledev *dev);
trble_result_e trble_netmgr_get_mac_addr(struct bledev *dev, uint8_t mac[TRBLE_BD_ADDR_MAX_LEN]);
trble_result_e trble_netmgr_set_sec_param(struct bledev *dev, trble_sec_param *sec_param);
trble_result_e trble_netmgr_get_bonded_device(struct bledev *dev, trble_bonded_device_list_s *device_list, uint16_t *device_count);
trble_result_e trble_netmgr_passkey_confirm(struct bledev *dev, uint8_t *conn_handle, uint8_t *confirm); 
trble_result_e trble_netmgr_delete_bond(struct bledev *dev, trble_addr *addr);
trble_result_e trble_netmgr_delete_bond_all(struct bledev *dev);
trble_result_e trble_netmgr_conn_is_active(struct bledev *dev, trble_conn_handle con_handle, bool *is_active);
trble_result_e trble_netmgr_conn_is_any_active(struct bledev *dev, bool *is_active);
trble_result_e trble_netmgr_conn_param_update(struct bledev *dev, trble_conn_handle *conn_handle, trble_conn_param *conn_param);
trble_result_e trble_netmgr_ioctl(struct bledev *dev, trble_msg_s *msg);

/*** Scanner(Observer) ***/
trble_result_e trble_netmgr_set_scan(struct bledev *dev, uint16_t scan_interval, uint16_t scan_window, trble_scan_type scan_type);
trble_result_e trble_netmgr_start_scan(struct bledev *dev, trble_scan_filter *filter);
trble_result_e trble_netmgr_stop_scan(struct bledev *dev);
trble_result_e trble_netmgr_scan_whitelist_add(struct bledev *dev, trble_addr *addr);
trble_result_e trble_netmgr_scan_whitelist_delete(struct bledev *dev, trble_addr *addr);
trble_result_e trble_netmgr_scan_whitelist_clear_all(struct bledev *dev);

/*** Central(Client) ***/
trble_result_e trble_netmgr_client_connect(struct bledev *dev, trble_conn_info *conn_info);
trble_result_e trble_netmgr_client_bond(struct bledev *dev, trble_conn_handle con_handle);
trble_result_e trble_netmgr_client_disconnect(struct bledev *dev, trble_conn_handle con_handle);
trble_result_e trble_netmgr_client_disconnect_all(struct bledev *dev);
trble_result_e trble_netmgr_connected_device_list(struct bledev *dev, trble_connected_list *out_connected_list);
trble_result_e trble_netmgr_connected_info(struct bledev *dev, trble_conn_handle conn_handle, trble_device_connected *out_connected_device);
trble_result_e trble_netmgr_operation_enable_notification(struct bledev *dev, trble_operation_handle *handle);
trble_result_e trble_netmgr_operation_enable_indication(struct bledev *dev, trble_operation_handle *handle);
trble_result_e trble_netmgr_operation_enable_notification_and_indication(struct bledev *dev, trble_operation_handle *handle);

trble_result_e trble_netmgr_operation_read(struct bledev *dev, trble_operation_handle *handle, trble_data *out_data);
trble_result_e trble_netmgr_operation_write(struct bledev *dev, trble_operation_handle *handle, trble_data *in_data);
trble_result_e trble_netmgr_operation_write_no_response(struct bledev *dev, trble_operation_handle *handle, trble_data *in_data);
trble_result_e trble_netmgr_write_read_queue_count(struct bledev *dev, trble_conn_handle *handle, uint8_t *count);

/*** Peripheral(Server) ***/
trble_result_e trble_netmgr_set_server_config(struct bledev *dev, trble_server_init_config *server);
trble_result_e trble_netmgr_get_profile_count(struct bledev *dev, uint16_t *count);
trble_result_e trble_netmgr_charact_notify(struct bledev *dev, trble_attr_handle attr_handle, trble_conn_handle con_handle, trble_data *data);
trble_result_e trble_netmgr_charact_indicate(struct bledev *dev, trble_attr_handle attr_handle, trble_conn_handle con_handle, trble_data *data);
trble_result_e trble_netmgr_indicate_queue_count(struct bledev *dev, trble_conn_handle *con_handle, uint8_t *count);
trble_result_e trble_netmgr_attr_set_data(struct bledev *dev, trble_attr_handle attr_handle, trble_data *data);
trble_result_e trble_netmgr_attr_get_data(struct bledev *dev, trble_attr_handle attr_handle, trble_data *data);
trble_result_e trble_netmgr_attr_reject(struct bledev *dev, trble_attr_handle attr_handle, uint8_t app_errorcode);
trble_result_e trble_netmgr_server_disconnect(struct bledev *dev, trble_conn_handle con_handle);
trble_result_e trble_netmgr_get_mac_addr_by_conn_handle(struct bledev *dev, trble_conn_handle con_handle, uint8_t bd_addr[TRBLE_BD_ADDR_MAX_LEN]);
trble_result_e trble_netmgr_get_conn_handle_by_addr(struct bledev *dev, uint8_t bd_addr[TRBLE_BD_ADDR_MAX_LEN], trble_conn_handle *con_handle);
trble_result_e trble_netmgr_set_gap_device_name(struct bledev *dev, uint8_t* device_name); 

/*** Advertiser(Broadcaster) ***/
trble_result_e trble_netmgr_set_adv_data(struct bledev *dev, trble_data *data);
trble_result_e trble_netmgr_set_adv_resp(struct bledev *dev, trble_data *data);
trble_result_e trble_netmgr_set_adv_type(struct bledev *dev, trble_adv_type_e adv_type, trble_addr *addr);
trble_result_e trble_netmgr_set_adv_interval(struct bledev *dev, uint16_t interval);
trble_result_e trble_netmgr_set_adv_txpower(struct bledev *dev, uint16_t tx_power);
trble_result_e trble_netmgr_start_adv(struct bledev *dev);
trble_result_e trble_netmgr_stop_adv(struct bledev *dev);
#if defined (RTK_BLE_5_0_AE_ADV_SUPPORT) && RTK_BLE_5_0_AE_ADV_SUPPORT
trble_result_e trble_netmgr_create_multi_adv(struct bledev *dev, uint8_t adv_event_prop, uint32_t primary_adv_interval[2],
													 uint8_t own_addr_type, uint8_t own_addr_val[TRBLE_BD_ADDR_MAX_LEN], uint8_t *adv_handle);
trble_result_e trble_netmgr_delete_multi_adv(struct bledev *dev, uint8_t adv_handle);
trble_result_e trble_netmgr_set_multi_adv_data(struct bledev *dev, uint8_t adv_handle, uint8_t *pdata, uint8_t len);
trble_result_e trble_netmgr_set_multi_resp_data(struct bledev *dev, uint8_t adv_handle, uint8_t *pdata, uint8_t len);
trble_result_e trble_netmgr_start_multi_adv(struct bledev *dev, uint8_t adv_handle);
trble_result_e trble_netmgr_stop_multi_adv(struct bledev *dev, uint8_t adv_handle);
#endif
trble_result_e trble_netmgr_coc_init(struct bledev *dev, trble_le_coc_init_config *le_coc);
trble_result_e trble_netmgr_coc_register_psm(struct bledev *dev, uint8_t is_reg, uint16_t psm);
trble_result_e trble_netmgr_coc_set_psm_security(struct bledev *dev, uint16_t le_psm, uint8_t active, uint8_t sec_mode, uint8_t key_size);
trble_result_e trble_netmgr_coc_set_param(struct bledev *dev, uint16_t value);
trble_result_e trble_netmgr_coc_get_param(struct bledev *dev, uint8_t param_type, uint16_t cid, uint16_t *value);
trble_result_e trble_netmgr_coc_connect(struct bledev *dev, uint16_t conn_handle, uint16_t le_psm);
trble_result_e trble_netmgr_coc_disconnect(struct bledev *dev, uint16_t cid);
trble_result_e trble_netmgr_coc_send_data(struct bledev *dev, uint16_t cid, uint16_t len, uint8_t *data);



struct trble_ops g_trble_drv_ops = {
	// Common
	.init = trble_netmgr_init,
	.deinit = trble_netmgr_deinit,
	.get_mac = trble_netmgr_get_mac_addr,
	.set_sec_param = trble_netmgr_set_sec_param,
	.passkey_confirm = trble_netmgr_passkey_confirm,
	.get_bonded_dev = trble_netmgr_get_bonded_device,
	.del_bond = trble_netmgr_delete_bond,
	.del_bond_all = trble_netmgr_delete_bond_all,
	.conn_is_active = trble_netmgr_conn_is_active,
	.conn_is_any_active = trble_netmgr_conn_is_any_active,
	.conn_param_update = trble_netmgr_conn_param_update,
	.drv_ioctl = trble_netmgr_ioctl,

	// Observer
	.set_scan = trble_netmgr_set_scan,
	.start_scan = trble_netmgr_start_scan,
	.stop_scan = trble_netmgr_stop_scan,
	.whitelist_add = trble_netmgr_scan_whitelist_add,
	.whitelist_delete = trble_netmgr_scan_whitelist_delete,
	.whitelist_clear_all = trble_netmgr_scan_whitelist_clear_all,
	
	// Client
	.client_connect = trble_netmgr_client_connect,
	.start_bond = trble_netmgr_client_bond,
	.client_disconnect = trble_netmgr_client_disconnect,
	.client_disconnect_all = trble_netmgr_client_disconnect_all,
	.conn_dev_list = trble_netmgr_connected_device_list,
	.conn_info = trble_netmgr_connected_info,
	.op_enable_noti = trble_netmgr_operation_enable_notification,
	.op_enable_indi = trble_netmgr_operation_enable_indication,
	.op_enable_noti_n_indi = trble_netmgr_operation_enable_notification_and_indication,
	.op_read = trble_netmgr_operation_read,
	.op_write = trble_netmgr_operation_write,
	.op_wrtie_no_resp = trble_netmgr_operation_write_no_response,
	.get_write_read_queue_cnt = trble_netmgr_write_read_queue_count,

	// Server
	.set_server_config = trble_netmgr_set_server_config,
	.get_profile_count = trble_netmgr_get_profile_count,
	.charact_noti = trble_netmgr_charact_notify,
	.charact_indi = trble_netmgr_charact_indicate,
	.get_indi_queue_cnt = trble_netmgr_indicate_queue_count,
	.attr_set_data = trble_netmgr_attr_set_data,
	.attr_get_data = trble_netmgr_attr_get_data,
	.attr_reject = trble_netmgr_attr_reject,
	.server_disconnect = trble_netmgr_server_disconnect,
	.get_mac_by_conn = trble_netmgr_get_mac_addr_by_conn_handle,
	.get_conn_by_mac = trble_netmgr_get_conn_handle_by_addr,
	.set_gap_device_name = trble_netmgr_set_gap_device_name,

	// Broadcaster
	.set_adv_data = trble_netmgr_set_adv_data,
	.set_adv_resp = trble_netmgr_set_adv_resp,
	.set_adv_type = trble_netmgr_set_adv_type,
	.set_adv_interval = trble_netmgr_set_adv_interval,
	.set_adv_txpower = trble_netmgr_set_adv_txpower,
	.start_adv = trble_netmgr_start_adv,
	.stop_adv = trble_netmgr_stop_adv,
	.one_shot_adv_init = NULL,
	.one_shot_adv_deinit = NULL,
	.one_shot_adv_set = NULL,
	.one_shot_adv = NULL,
#if defined (RTK_BLE_5_0_AE_ADV_SUPPORT) && RTK_BLE_5_0_AE_ADV_SUPPORT
	.create_multi_adv = trble_netmgr_create_multi_adv,
	.delete_multi_adv = trble_netmgr_delete_multi_adv,
	.set_multi_adv_data = trble_netmgr_set_multi_adv_data,
	.set_multi_resp_data = trble_netmgr_set_multi_resp_data,
	.set_multi_adv_type = NULL,
	.set_multi_adv_interval = NULL,
	.set_multi_adv_tx_power = NULL,
	.start_multi_adv = trble_netmgr_start_multi_adv,
	.stop_multi_adv = trble_netmgr_stop_multi_adv,
#endif
	.le_coc_init = trble_netmgr_coc_init,
	.coc_register_psm = trble_netmgr_coc_register_psm,
	.coc_set_psm_security = trble_netmgr_coc_set_psm_security,
	.coc_set_param = trble_netmgr_coc_set_param,
	.coc_get_param = trble_netmgr_coc_get_param,
	.coc_connect = trble_netmgr_coc_connect,
	.coc_disconnect = trble_netmgr_coc_disconnect,
	.coc_send_data = trble_netmgr_coc_send_data,
};

trble_result_e trble_netmgr_init(struct bledev *dev, trble_client_init_config *client, trble_server_init_config *server)
{
	trble_result_e ret = TRBLE_INVALID_ARGS;
	if (!wifi_is_running(0)) {
		TRBLE_TEST_ERR("[TRBLE] WiFi is off. Please turn on WiFi first.\n");
		return TRBLE_FAIL;
	}
#ifdef CONFIG_AMEBASMART_BLE_SCATTERNET
	if (client != NULL && server != NULL) {
		ret = rtw_ble_combo_init(client, server);
	}
#elif defined(CONFIG_AMEBASMART_BLE_CENTRAL)
	if (client != NULL) {
		ret = rtw_ble_client_init(client);
	}
#elif defined(CONFIG_AMEBASMART_BLE_PERIPHERAL)
	if (server != NULL) {
		ret = rtw_ble_server_init(server);
	}
#endif
	if (ret == TRBLE_SUCCESS) {
		ret = rtw_ble_server_get_mac_address(dev->hwaddr);

		if (ret != TRBLE_SUCCESS) {
			TRBLE_TEST_ERR("[TRBLE] Fail to get BLE mac\n");
		} else {
			_reverse_mac(dev->hwaddr, NULL);
		}
	}
	return ret;
}

trble_result_e trble_netmgr_deinit(struct bledev *dev)
{
	trble_result_e ret = TRBLE_FAIL;
#ifdef CONFIG_AMEBASMART_BLE_SCATTERNET
	ret = rtw_ble_combo_deinit();
#elif defined(CONFIG_AMEBASMART_BLE_CENTRAL)
	ret = rtw_ble_client_deinit();
#elif defined(CONFIG_AMEBASMART_BLE_PERIPHERAL)
	ret = rtw_ble_server_deinit();
#endif
	if (ret == TRBLE_SUCCESS) {
		memset(dev->hwaddr, 0, TRBLE_BD_ADDR_MAX_LEN);
	}
	return ret;
}

trble_result_e trble_netmgr_get_mac_addr(struct bledev *dev, uint8_t mac[TRBLE_BD_ADDR_MAX_LEN])
{
	if (_check_mac_empty(dev->hwaddr)) {
		if (!rtk_bt_le_gap_get_bd_addr(mac)) {
			return TRBLE_FAIL;
		}
	} else {
		memcpy(mac, dev->hwaddr, TRBLE_BD_ADDR_MAX_LEN);
	}
	return TRBLE_SUCCESS;
}

trble_result_e trble_netmgr_get_bonded_device(struct bledev *dev, trble_bonded_device_list_s *device_list, uint16_t *device_count)
{
	(void)dev;
	int i;
	trble_result_e ret = rtw_ble_server_get_bonded_device(device_list, device_count);
	
	if (ret == TRBLE_SUCCESS) {
		for (i = 0; i < *device_count; i++) {
			_reverse_mac(device_list[i].bd_addr.mac, NULL);
		}
	}

	return ret;
}

trble_result_e trble_netmgr_set_sec_param(struct bledev *dev, trble_sec_param *sec_param)
{
	(void)dev;
	trble_sec_param sec_param_input;
	sec_param_input.io_cap = sec_param->io_cap;
	sec_param_input.oob_data_flag = sec_param->oob_data_flag;
	sec_param_input.bond_flag = sec_param->bond_flag;
	sec_param_input.mitm_flag = sec_param->mitm_flag;
	sec_param_input.sec_pair_flag = sec_param->sec_pair_flag;
	sec_param_input.sec_pair_only_flag = sec_param->sec_pair_only_flag;
	sec_param_input.use_fixed_key = sec_param->use_fixed_key;
	sec_param_input.fixed_key = sec_param->fixed_key;
	return rtw_ble_sm_set_security_param(sec_param_input);
} 

trble_result_e trble_netmgr_passkey_confirm(struct bledev *dev, uint8_t *conn_handle, uint8_t *confirm)
{ 
	(void)dev;
	return rtw_ble_pairing_passkey_confirm(conn_handle, confirm);
} 

trble_result_e trble_netmgr_delete_bond(struct bledev *dev, trble_addr *addr)
{
	(void)dev;
	trble_addr t_addr[1] = { 0, };
	t_addr->type = addr->type;
	_reverse_mac(addr->mac, t_addr->mac);
	return rtw_ble_client_delete_bond(t_addr);
}

trble_result_e trble_netmgr_delete_bond_all(struct bledev *dev)
{
	(void)dev;
	return rtw_ble_client_delete_bond_all();
}

trble_result_e trble_netmgr_conn_is_active(struct bledev *dev, trble_conn_handle con_handle, bool *is_active)
{
	(void)dev;
	*is_active = rtw_ble_server_conn_is_active(con_handle);
	return TRBLE_SUCCESS;
}

trble_result_e trble_netmgr_conn_is_any_active(struct bledev *dev, bool *is_active)
{
	(void)dev;
	*is_active = rtw_ble_server_conn_is_any_active();
	return TRBLE_SUCCESS;
}

trble_result_e trble_netmgr_conn_param_update(struct bledev *dev, trble_conn_handle *conn_handle, trble_conn_param *conn_param)
{
	(void)dev;
	if (conn_param->role == TRBLE_SLAVE_CONN_PARAM_UPDATE) {
		return rtw_ble_server_conn_param_update(conn_handle, conn_param);
	} else if (conn_param->role == TRBLE_MASTER_CONN_PARAM_UPDATE) {
		return rtw_ble_client_conn_param_update(conn_handle, conn_param);
	} else {
		return TRBLE_FAIL;
	}
	return TRBLE_SUCCESS;
}

trble_result_e trble_netmgr_ioctl(struct bledev *dev, trble_msg_s *msg)
{
	(void)dev;
	trble_result_e ret = TRBLE_UNSUPPORTED;

	if (msg->cmd == TRBLE_MSG_GET_VERSION) {
		uint8_t *version = (uint8_t *)msg->data;
		ret = rtw_ble_server_get_version(version);
	}
	return ret;
}

/*** Scanner(Observer) ***/
trble_result_e trble_netmgr_set_scan(struct bledev *dev, uint16_t scan_interval, uint16_t scan_window, trble_scan_type scan_type)
{
	(void)dev;
	return rtw_ble_client_set_scan(scan_interval, scan_window, scan_type);
}

trble_result_e trble_netmgr_start_scan(struct bledev *dev, trble_scan_filter *filter)
{
	(void)dev;
	return rtw_ble_client_start_scan_with_filter(filter, filter->whitelist_enable);
}

trble_result_e trble_netmgr_stop_scan(struct bledev *dev)
{
	(void)dev;
	return rtw_ble_client_stop_scan();
}

trble_result_e trble_netmgr_scan_whitelist_add(struct bledev *dev, trble_addr *addr)
{
	(void)dev;
	trble_addr t_addr[1] = { 0, };
	t_addr->type = addr->type;
	_reverse_mac(addr->mac, t_addr->mac);
	return rtw_ble_client_scan_whitelist_add(t_addr);
}

trble_result_e trble_netmgr_scan_whitelist_delete(struct bledev *dev, trble_addr *addr)
{
	(void)dev;
	trble_addr t_addr[1] = { 0, };
	t_addr->type = addr->type;
	_reverse_mac(addr->mac, t_addr->mac);
	return rtw_ble_client_scan_whitelist_delete(t_addr);
}

trble_result_e trble_netmgr_scan_whitelist_clear_all(struct bledev *dev)
{
	(void)dev;
	return rtw_ble_client_scan_whitelist_clear_all();
}

/*** Central(Client) ***/
trble_result_e trble_netmgr_client_connect(struct bledev *dev, trble_conn_info *conn_info)
{
	(void)dev;
	trble_conn_info conn_info_copy[1] = { 0, };
	memcpy(conn_info_copy, conn_info, sizeof(trble_conn_info));
	_reverse_mac(conn_info_copy->addr.mac, NULL);
	return rtw_ble_client_connect(conn_info_copy, conn_info_copy->is_secured_connect);
}

trble_result_e trble_netmgr_client_bond(struct bledev *dev, trble_conn_handle con_handle)
{
	(void)dev;
	return rtw_ble_client_bond(con_handle);
}

trble_result_e trble_netmgr_client_disconnect(struct bledev *dev, trble_conn_handle con_handle)
{
	(void)dev;
	return rtw_ble_client_disconnect(con_handle);
}

trble_result_e trble_netmgr_client_disconnect_all(struct bledev *dev)
{
	(void)dev;
	return rtw_ble_client_disconnect_all();
}

trble_result_e trble_netmgr_connected_device_list(struct bledev *dev, trble_connected_list *out_connected_list)
{
	(void)dev;
	return rtw_ble_client_read_connected_device_list(out_connected_list);
}

trble_result_e trble_netmgr_connected_info(struct bledev *dev, trble_conn_handle conn_handle, trble_device_connected *out_connected_device)
{
	(void)dev;
	return rtw_ble_client_read_connected_info(conn_handle, out_connected_device);
}

trble_result_e trble_netmgr_operation_enable_notification(struct bledev *dev, trble_operation_handle *handle)
{
	(void)dev;
	return rtw_ble_client_operation_enable_notification(handle);
}

trble_result_e trble_netmgr_operation_enable_indication(struct bledev *dev, trble_operation_handle *handle)
{
	(void)dev;
	return rtw_ble_client_operation_enable_indication(handle);
}

trble_result_e trble_netmgr_operation_enable_notification_and_indication(struct bledev *dev, trble_operation_handle *handle)
{
	(void)dev;
	return rtw_ble_client_operation_enable_notification_and_indication(handle);
}

trble_result_e trble_netmgr_operation_read(struct bledev *dev, trble_operation_handle *handle, trble_data *out_data)
{
	(void)dev;
	return rtw_ble_client_operation_read(handle, out_data);
}

trble_result_e trble_netmgr_operation_write(struct bledev *dev, trble_operation_handle *handle, trble_data *in_data)
{
	(void)dev;
	return rtw_ble_client_operation_write(handle, in_data);
}

trble_result_e trble_netmgr_operation_write_no_response(struct bledev *dev, trble_operation_handle *handle, trble_data *in_data)
{
	(void)dev;
	return rtw_ble_client_operation_write_no_response(handle, in_data);
}

trble_result_e trble_netmgr_write_read_queue_count(struct bledev *dev, trble_conn_handle *handle, uint8_t *count)
{
	(void)dev;
	return rtw_ble_client_write_read_queue_cnt(handle, count);
}

/*** Peripheral(Server) ***/
trble_result_e trble_netmgr_set_server_config(struct bledev *dev, trble_server_init_config *server)
{
	(void)dev;
	trble_result_e ret = TRBLE_FAIL;
#ifdef CONFIG_AMEBASMART_BLE_SCATTERNET
	if (server != NULL) {
		ret = rtw_ble_combo_set_server_config(server);
	}
#endif
	return ret;
}

trble_result_e trble_netmgr_get_profile_count(struct bledev *dev, uint16_t *count)
{
	(void)dev;
	*count = rtw_ble_server_get_profile_count();
	return TRBLE_SUCCESS;
}

trble_result_e trble_netmgr_charact_notify(struct bledev *dev, trble_attr_handle attr_handle, trble_conn_handle con_handle, trble_data *data)
{
	(void)dev;
	return rtw_ble_server_charact_notify(attr_handle, con_handle, data->data, data->length);
}

trble_result_e trble_netmgr_charact_indicate(struct bledev *dev, trble_attr_handle attr_handle, trble_conn_handle con_handle, trble_data *data)
{
	(void)dev;
	return rtw_ble_server_charact_indicate(attr_handle, con_handle, data->data, data->length);
}

trble_result_e trble_netmgr_indicate_queue_count(struct bledev *dev, trble_conn_handle *con_handle, uint8_t *count)
{
	(void)dev;
	return rtw_ble_server_indicate_queue_cnt(con_handle, count);
}

trble_result_e trble_netmgr_attr_set_data(struct bledev *dev, trble_attr_handle attr_handle, trble_data *data)
{
	(void)dev;
	trble_result_e ret = rtw_ble_server_att_set_data_ptr(attr_handle, data->data);
	if (ret != TRBLE_SUCCESS) {
		return ret;
	}
	ret = rtw_ble_server_att_set_length(attr_handle, data->length);
	return ret;
}

trble_result_e trble_netmgr_attr_get_data(struct bledev *dev, trble_attr_handle attr_handle, trble_data *data)
{
	(void)dev;
	trble_result_e ret = TRBLE_SUCCESS;

	if (data != NULL && data->data != NULL) {
		data->data = rtw_ble_server_att_get_data_ptr(attr_handle);
		data->length = rtw_ble_server_att_get_length(attr_handle);
	} else {
		return TRBLE_FAIL;
	}
	if (data->data == NULL || data->length == 0) {
		ret = TRBLE_FAIL;
	}
	return ret;
}

trble_result_e trble_netmgr_attr_reject(struct bledev *dev, trble_attr_handle attr_handle, uint8_t app_errorcode)
{
	(void)dev;
	return rtw_ble_server_reject(attr_handle, app_errorcode);
}

trble_result_e trble_netmgr_server_disconnect(struct bledev *dev, trble_conn_handle con_handle)
{
	(void)dev;
	return rtw_ble_server_disconnect(con_handle);
}

trble_result_e trble_netmgr_get_mac_addr_by_conn_handle(struct bledev *dev, trble_conn_handle con_handle, uint8_t bd_addr[TRBLE_BD_ADDR_MAX_LEN])
{
	(void)dev;
	trble_result_e ret = TRBLE_SUCCESS;
	uint8_t *bd_addr_reverse;
	bd_addr_reverse = rtw_ble_server_get_mac_address_by_conn_handle(con_handle);

	if (bd_addr_reverse == NULL) {
		return TRBLE_FAIL;
	}
	_reverse_mac(bd_addr_reverse, bd_addr);

	return ret;
}

trble_result_e trble_netmgr_get_conn_handle_by_addr(struct bledev *dev, uint8_t bd_addr[TRBLE_BD_ADDR_MAX_LEN], trble_conn_handle *con_handle)
{
	(void)dev;
	uint8_t addr[TRBLE_BD_ADDR_MAX_LEN];
	_reverse_mac(bd_addr, addr);
	*con_handle = rtw_ble_server_get_conn_handle_by_address(addr);
	if (*con_handle < 16 || *con_handle > 26) {
		return TRBLE_FAIL;
	}
	return TRBLE_SUCCESS;
}

trble_result_e trble_netmgr_set_gap_device_name(struct bledev *dev, uint8_t* device_name)
{
	(void)dev;
	return rtw_ble_server_set_device_name(device_name); 
}


/*** Advertiser(Broadcaster) ***/
trble_result_e trble_netmgr_set_adv_data(struct bledev *dev, trble_data *data)
{
	(void)dev;
	return rtw_ble_server_set_adv_data(data->data, data->length);
}

trble_result_e trble_netmgr_set_adv_resp(struct bledev *dev, trble_data *data)
{
	(void)dev;
	return rtw_ble_server_set_adv_name(data->data, data->length);
}

trble_result_e trble_netmgr_set_adv_type(struct bledev *dev, trble_adv_type_e adv_type, trble_addr *addr)
{
	(void)dev;
	return rtw_ble_server_set_adv_type(adv_type, addr);
}

trble_result_e trble_netmgr_set_adv_interval(struct bledev *dev, uint16_t interval)
{
	(void)dev;
	return rtw_ble_server_set_adv_interval(interval);
}

trble_result_e trble_netmgr_set_adv_txpower(struct bledev *dev, uint16_t tx_power)
{
	(void)dev;
	return rtw_ble_server_set_adv_txpower(tx_power);
}

trble_result_e trble_netmgr_stop_adv(struct bledev *dev)
{
	(void)dev;
	return rtw_ble_server_stop_adv();
}

trble_result_e trble_netmgr_start_adv(struct bledev *dev)
{
	(void)dev;
	return rtw_ble_server_start_adv();
}

#if defined (RTK_BLE_5_0_AE_ADV_SUPPORT) && RTK_BLE_5_0_AE_ADV_SUPPORT
trble_result_e trble_netmgr_create_multi_adv(struct bledev *dev, uint8_t adv_event_prop, uint32_t *primary_adv_interval,
													uint8_t own_addr_type, uint8_t *own_addr_val, uint8_t *adv_handle)
{
	(void)dev;
	return rtw_ble_server_create_multi_adv(adv_event_prop, primary_adv_interval,
										 own_addr_type, own_addr_val, adv_handle);
}

trble_result_e trble_netmgr_delete_multi_adv(struct bledev *dev, uint8_t adv_handle)
{
	(void)dev;
	return rtw_ble_server_delete_multi_adv(adv_handle);
}

trble_result_e trble_netmgr_set_multi_adv_data(struct bledev *dev, uint8_t adv_handle, uint8_t *pdata, uint8_t len)
{
	(void)dev;
	return rtw_ble_server_set_multi_adv_data(adv_handle, pdata, len);
}

trble_result_e trble_netmgr_set_multi_resp_data(struct bledev *dev, uint8_t adv_handle, uint8_t *pdata, uint8_t len)
{
	(void)dev;
	return rtw_ble_server_set_multi_resp_data(adv_handle, pdata, len);
}

trble_result_e trble_netmgr_start_multi_adv(struct bledev *dev, uint8_t adv_handle)
{
	(void)dev;
	return rtw_ble_server_start_multi_adv(adv_handle);
}

trble_result_e trble_netmgr_stop_multi_adv(struct bledev *dev, uint8_t adv_handle)
{
	(void)dev;
	int retn = rtw_ble_server_stop_multi_adv(adv_handle);
	return retn;
}
#endif

trble_result_e trble_netmgr_coc_init(struct bledev *dev, trble_le_coc_init_config *le_coc)
{
	(void)dev;
	return rtw_ble_le_coc_init(le_coc);
}

trble_result_e trble_netmgr_coc_register_psm(struct bledev *dev, uint8_t is_reg, uint16_t psm)
{
	(void)dev;
	return rtk_bt_le_gap_coc_register_psm(is_reg, psm);
}

trble_result_e trble_netmgr_coc_set_psm_security(struct bledev *dev, uint16_t le_psm, uint8_t active,
											uint8_t sec_mode,
											uint8_t key_size)
{
	(void)dev;
	return rtk_bt_le_gap_coc_set_psm_security(le_psm, active, sec_mode, key_size);
}

trble_result_e trble_netmgr_coc_set_param(struct bledev *dev, uint16_t value)
{
	(void)dev;
	uint8_t param_type = 1;
	return rtk_bt_le_gap_coc_set_param(param_type, value);
}

trble_result_e trble_netmgr_coc_get_param(struct bledev *dev, uint8_t param_type, uint16_t cid, uint16_t *value)
{
	(void)dev;
	uint8_t ret = rtk_bt_le_gap_coc_get_chan_param(param_type, cid, value);
	return ret;
}

trble_result_e trble_netmgr_coc_connect(struct bledev *dev, uint16_t conn_handle, uint16_t le_psm)
{
	(void)dev;
	return rtk_bt_le_gap_coc_connect(conn_handle, le_psm);
}

trble_result_e trble_netmgr_coc_disconnect(struct bledev *dev, uint16_t cid)
{
	(void)dev;
	return rtk_bt_le_gap_coc_disconnect(cid);
}

trble_result_e trble_netmgr_coc_send_data(struct bledev *dev, uint16_t cid, uint16_t len, uint8_t *data)
{
	(void)dev;
	return rtk_bt_le_gap_coc_send_data(cid, len, data);
}

trble_result_e trble_netmgr_fw_reset(void)
{
	trble_post_event(LWNL_EVT_BLE_COMMON_WATCHDOG_RESET, NULL , 0);
	return TRBLE_SUCCESS;
}
