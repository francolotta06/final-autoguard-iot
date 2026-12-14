const ctx = document.getElementById('chartDistancia').getContext('2d');
const chart = new Chart(ctx, {
  type: 'line',
  data: {
    labels: [],
    datasets: [{
      label: 'Distancia (cm)',
      data: [],
      borderColor: '#3b82f6',
      backgroundColor: 'rgba(59, 130, 246, 0.15)',
      tension: 0.3,
      fill: true,
      pointRadius: 3
    }]
  },
  options: {
    responsive: true,
    animation: false,
    scales: {
      y: { beginAtZero: true, grid: { color: '#334155' }, ticks: { color: '#94a3b8' } },
      x: { grid: { display: false }, ticks: { color: '#94a3b8', maxTicksLimit: 8 } }
    },
    plugins: { legend: { labels: { color: '#f8fafc' } } }
  }
});

async function actualizarTiempoReal() {
  try {
    const res = await fetch('/api/estado');
    const data = await res.json();

    const badge = document.getElementById('connBadge');
    badge.textContent = data.conectado ? '● Arduino Conectado' : '○ Arduino Desconectado';
    badge.className = data.conectado ? 'badge online' : 'badge';

    document.getElementById('kpiDistancia').textContent = data.distancia === -1 ? 'Sin eco' : `${data.distancia} cm`;
    document.getElementById('kpiBase').textContent = `Base vigilancia: ${data.base} cm`;
    document.getElementById('kpiModo').textContent = data.modo;
    document.getElementById('kpiEstadoTxt').textContent = `Estado: ${data.estado}`;
    document.getElementById('kpiAlarma').textContent = data.alarma ? '🚨 ALARMA DISPARADA' : 'Alarma: En espera';
    document.getElementById('kpiBuzzer').textContent = data.silencio ? '🔇 SILENCIADO' : '🔊 ACTIVO';

    document.getElementById('ledVerde').classList.toggle('on', ['VERDE', 'VIGILANDO'].includes(data.estado));
    document.getElementById('ledAmarillo').classList.toggle('on', ['AMARILLA', 'CALIBRANDO'].includes(data.estado));
    document.getElementById('ledRojo').classList.toggle('on', ['ROJA', 'CRITICA', 'ALARMA'].includes(data.estado));
  } catch (e) {
    console.error(e);
  }
}

async function actualizarHistorial() {
  try {
    const res = await fetch('/api/historial');
    const rows = await res.json();

    chart.data.labels = rows.map(r => r.timestamp.split(' ')[1] || r.timestamp);
    chart.data.datasets[0].data = rows.map(r => r.distancia === -1 ? null : r.distancia);
    chart.update();

    const tbody = document.getElementById('tablaHistorial');
    tbody.innerHTML = [...rows].reverse().slice(0, 15).map(r => `
      <tr>
        <td>${r.timestamp.split(' ')[1] || r.timestamp}</td>
        <td>${r.modo}</td>
        <td>${r.distancia === -1 ? 'Sin eco' : r.distancia + ' cm'}</td>
        <td><span class="tag tag-${r.estado}">${r.estado}</span></td>
      </tr>
    `).join('');
  } catch (e) {
    console.error(e);
  }
}

async function enviarComando(cmd) {
  const res = await fetch('/api/comando', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ cmd })
  });
  if (!res.ok) {
    const err = await res.json();
    alert('Error: ' + err.error);
  }
}

async function limpiarHistorial() {
  await fetch('/api/historial', { method: 'DELETE' });
  actualizarHistorial();
}

setInterval(actualizarTiempoReal, 300);
setInterval(actualizarHistorial, 2000);
actualizarTiempoReal();
actualizarHistorial();