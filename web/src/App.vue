<script setup lang="ts">
import { computed, ref } from 'vue'
import { NConfigProvider, NMessageProvider, darkTheme } from 'naive-ui'
import Home from './views/Home.vue'

const dark = ref(false)
const theme = computed(() => (dark.value ? darkTheme : null))
</script>

<template>
  <n-config-provider :theme="theme">
    <n-message-provider>
      <Home v-model:dark="dark" />
    </n-message-provider>
  </n-config-provider>
</template>
