/****************************************************************************
 *
 * Copyright 2019 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND,
 * either express or implied. See the License for the specific
 * language governing permissions and limitations under the License.
 *
 ****************************************************************************/
/****************************************************************************
 * Included Files
 ****************************************************************************/
#include <tinyara/config.h>
#include <debug.h>
#include <queue.h>
#include <errno.h>
#include <string.h>
#include <mqueue.h>
#include <signal.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <tinyara/preference.h>

struct key_cb_list_s {
	struct key_cb_list_s *flink;
	char *key;
	int type;
	sq_queue_t cb_list; // node type : key_cb_node_t
};
typedef struct key_cb_list_s key_cb_list_t;

struct key_cb_node_s {
	struct key_cb_node_s *flink;
	int pid;
	preference_changed_cb cb_func;
	void *cb_data;
};
typedef struct key_cb_node_s key_cb_node_t;

static sq_queue_t g_key_cb_list; // node type : key_cb_list_t

/****************************************************************************
 * Private Functions
 ****************************************************************************/
static key_cb_list_t *preference_get_key_cb_list(int type, const char *key)
{
	key_cb_list_t *ptr;

	ptr = (key_cb_list_t *)sq_peek(&g_key_cb_list);
	while (ptr != NULL) {
		if (ptr->type == type && !strncmp(ptr->key, key, strlen(ptr->key) + 1)) {
			return ptr;
		}
		ptr = (key_cb_list_t *)sq_next(ptr);
	}

	return ptr;
}

/****************************************************************************
 * Name: preference_find_cb_node
 *
 * Description:
 *   Find a callback node for the given PID in the callback list.
 *   Returns NULL if not found.
 *
 ****************************************************************************/
static key_cb_node_t *preference_find_cb_node(key_cb_list_t *list, pid_t pid)
{
	key_cb_node_t *node;

	if (list == NULL) {
		return NULL;
	}

	for (node = (key_cb_node_t *)sq_peek(&list->cb_list); node;
		 node = (key_cb_node_t *)sq_next((FAR sq_entry_t *)node)) {
		if (node->pid == pid) {
			return node;
		}
	}

	return NULL;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/
#if !defined(CONFIG_DISABLE_MQUEUE) && !defined(CONFIG_DISABLE_SIGNAL)
void preference_send_cb_msg(int type, const char *key)
{
	int ret;
	mqd_t send_mq;
	struct mq_attr attr;
	char q_name[PREFERENCE_CBMQ_LEN];
	char *key_copy;
	key_cb_node_t *node;
	key_cb_list_t *list;
	preference_callback_t data;

	attr.mq_msgsize = sizeof(preference_callback_t);
	attr.mq_maxmsg = PREFERNENCE_CBMSG_MAX;
	attr.mq_flags = 0;

	list = preference_get_key_cb_list(type, key);
	if (!list) {
		/* No registered callbacks for 'key' */
		return;
	}

	/* The message queue transports only the struct bytes (mq_dosend()
	 * copies them into its own message node), so carry a heap copy of
	 * the key: the setter's key buffer may be gone by the time the
	 * receiver dereferences it after SIG_PREFERENCE.  Ownership of the
	 * copy transfers to the queued message when mq_send() succeeds -
	 * the receiver frees it in preference_signal_cb(); until then the
	 * sender is responsible for freeing it.
	 */
	memset(&data, 0, sizeof(preference_callback_t));
	data.type = type;

	/* Traverse through the list of callbacks */
	node = (key_cb_node_t *)sq_peek(&list->cb_list);
	while (node) {
		/* Create message queue to receive notification messages */
		snprintf(q_name, PREFERENCE_CBMQ_LEN, "%s%d", PREFERENCE_CBMSG_MQ, node->pid);
		send_mq = mq_open(q_name, O_WRONLY | O_CREAT, 0666, &attr);
		if (send_mq == (mqd_t)ERROR) {
			prefdbg("Failed to open mq '%s', errno %d\n", q_name, errno);
			return;
		}

		key_copy = strdup(key);
		if (key_copy == NULL) {
			mq_close(send_mq);
			prefdbg("Failed to allocate key copy\n");
			return;
		}

		data.key = key_copy;
		data.cb_func = node->cb_func;
		data.cb_data = node->cb_data;

		/* Send callback message */
		ret = mq_send(send_mq, (char *)&data, sizeof(preference_callback_t), 50);
		mq_close(send_mq);
		if (ret == OK) {
			ret = kill(node->pid, SIG_PREFERENCE);
			if (ret != OK) {
				/* key_copy is now owned by the queued message */
				prefdbg("Failed to send signal, pid %d errno %d\n", node->pid, errno);
				goto errout_with_unlink;
			}
		} else {
			/* Message not queued - the sender still owns the key copy */
			PREFERENCE_FREE(key_copy);
			prefdbg("Failed to send mq %s, errno %d\n", q_name, errno);
			goto errout_with_unlink;
		}
		node = (key_cb_node_t *)sq_next(node);
	}
	/* Successfully completed processing all callbacks */
	return;

errout_with_unlink:
	mq_unlink(q_name);
}
#endif

int preference_register_callback(preference_callback_t *data)
{
	int ret;
	bool result;
	key_cb_list_t *list;
	key_cb_node_t *node;

	if ((data == NULL) || (data->key == NULL) || (data->cb_func == NULL)) {
		return PREFERENCE_INVALID_PARAMETER;
	}

	ret = preference_check_key(data->type, data->key, &result);
	if (ret < 0) {
		prefdbg("Failed to check key, ret %d\n", ret);
		return ret;
	} else if (result == false) {
		prefdbg("Key %s is not existing\n", data->key);
		return PREFERENCE_KEY_NOT_EXIST;
	}

	list = preference_get_key_cb_list(data->type, data->key);
	if (list == NULL) {
		/* Make a new callback list of key */
		list = (key_cb_list_t *)PREFERENCE_ALLOC(sizeof(key_cb_list_t));
		if (list == NULL) {
			return PREFERENCE_OUT_OF_MEMORY;
		}
		sq_init(&list->cb_list);
		list->flink = NULL;
		list->key = strdup(data->key);
		list->type = data->type;
		sq_addlast((FAR sq_entry_t *)list, &g_key_cb_list);
	}
	node = preference_find_cb_node(list, getpid());
	if (node) {
		node->cb_func = data->cb_func;
		node->cb_data = data->cb_data;
		return OK;
	}
	node = (key_cb_node_t *)PREFERENCE_ALLOC(sizeof(key_cb_node_t));
	if (node == NULL) {
		prefdbg("Failed to allocate cb node\n");
		if (sq_empty(&list->cb_list)) {
			sq_rem((FAR sq_entry_t *)list, &g_key_cb_list);
			PREFERENCE_FREE(list->key);
			PREFERENCE_FREE(list);
		}
		return PREFERENCE_OUT_OF_MEMORY;
	}
	node->pid = getpid();
	node->cb_func = data->cb_func;
	node->cb_data = data->cb_data;

	sq_addlast((FAR sq_entry_t *)node, &list->cb_list);

	return OK;
}

int preference_unregister_callback(const char *key, int type)
{
	int ret;
	int pid;
	bool result;
	key_cb_list_t *list;
	key_cb_node_t *node;

	ret = preference_check_key(type, key, &result);
	if (ret < 0) {
		prefdbg("Failed to check key, ret %d\n", ret);
		return ret;
	} else if (result == false) {
		prefdbg("Key %s is not existing\n", key);
		return PREFERENCE_KEY_NOT_EXIST;
	}

	list = preference_get_key_cb_list(type, key);
	if (list == NULL) {
		prefdbg("Callback is not registered for key %s\n", key);
		return PREFERENCE_NOT_REGISTERED;
	}

	/* Search the registered callback in key callback list */
	pid = getpid();
	node = (key_cb_node_t *)sq_peek(&list->cb_list);
	while (node != NULL) {
		if (node->pid == pid) {
			sq_rem((FAR sq_entry_t *)node, &list->cb_list);
			PREFERENCE_FREE(node);
			break;
		}
		node = (key_cb_node_t *)sq_next(node);
	}

	/* Free if a list of callback is empty */
	if (sq_empty(&list->cb_list)) {
		sq_rem((FAR sq_entry_t *)list, &g_key_cb_list);
		PREFERENCE_FREE(list->key);
		PREFERENCE_FREE(list);
	}

	return OK;
}

void preference_clear_callbacks(pid_t pid)
{
	key_cb_list_t *list;
	key_cb_node_t *node;

	list = (key_cb_list_t *)sq_peek(&g_key_cb_list);

	while (list) {
		node = (key_cb_node_t *)sq_peek(&list->cb_list);
		while (node) {
			if (node->pid == pid) {
				sq_rem((FAR sq_entry_t *)node, &list->cb_list);
				/* Free if a list of callback is empty */
				if (sq_empty(&list->cb_list)) {
					sq_rem((FAR sq_entry_t *)list, &g_key_cb_list);
					PREFERENCE_FREE(list->key);
					PREFERENCE_FREE(list);
					list = NULL;
				}
				PREFERENCE_FREE(node);
				break;
			}
			node = (key_cb_node_t *)sq_next(node);
		}
		if (list == NULL) {
			list = (key_cb_list_t *)sq_peek(&g_key_cb_list);
		} else {
			list = (key_cb_list_t *)sq_next(list);
		}
	}
}
