# Свои звуки

Сюда кладутся **личные** файлы. Эта папка не выкладывается в репозиторий
(см. `.gitignore`): в клоне будет только этот README.

## Три способа, от простого к точному

### 1. Скачать готовый набор целиком (ничего не переименовывая)

```bash
cd assets/audio
git clone --depth 1 https://github.com/sourcesounds/hl2 gl2
```

Или скачать ZIP с GitHub и распаковать так, чтобы вышло:

```
assets/audio/gl2/player/footsteps/concrete1.wav
assets/audio/gl2/ui/buttonclick.wav
assets/audio/gl2/physics/wood/wood_box_impact_soft2.wav
```

Если внутри окажется лишний уровень (`gl2/sound/player/...`) — движок
найдёт и так, это учтено.

**Больше ничего делать не нужно.** Игра знает, какие файлы за что
отвечают (`src/t_sndmap.c`), и берёт их прямо оттуда. Папка `gl2/` в
`.gitignore` — в репозиторий она не попадёт.

### 2. Заменить что-то одно своим файлом

```
assets/audio/custom/player/footsteps/concrete1.wav   → шаг, вариант 1
assets/audio/custom/ui/buttonclick.wav               → щелчок интерфейса
```

Путь внутри `custom/` — это тот же путь, что в наборе. Своё важнее
скачанного: `custom/` грузится последним.

### 3. Сказать движку своё соответствие

Файл `assets/audio/custom/roles.txt` (тоже не в репозитории):

```
# роль = путь1, путь2, ...   (первый найденный и играет)
snd_coin    = my/sounds/coins1.wav, my/sounds/coins2.wav
snd_chest   = my/sounds/lid_creak.wav
snd_pickup  = items/battery_pickup
```

Своё правило **перекрывает** встроенное целиком — «хочу свои монеты»
значит «только мои». Роль можно и придумать новую, но её должен кто-то
звать из игры (таблица ролей — в `src/t_sndmap.c`).

Звёздочка после роли делает её **набором** — играет случайный файл из
списка, а не первый:

```
snd_pluck* = my/grass1.wav, my/grass2.wav, my/grass3.wav
```

---

## Как называются роли

| роль | когда звучит | что берётся из набора |
|---|---|---|
| `snd_step` | шаг при ходьбе | `player/footsteps/concrete1..4` |
| `snd_bag_open` | открыл сумку | `wood_box_impact_soft2` |
| `snd_bag_close` | закрыл сумку; взял шкаф | `wood_box_impact_soft3` |
| `snd_pickup` | взял предмет | `items/battery_pickup` |
| `snd_coin` | монеты | `ambient/levels/labs/coinslot1` |
| `snd_deny` | отказ | `common/wpn_denyselect` |
| `snd_ui_click` | щелчок, тик, записка | `ui/buttonclick` |
| `snd_chest` | открыл сундук | `doors/door_squeek1` |
| `snd_drop` | выбросил вещь | `body_medium_impact_soft1` |
| `snd_pluck_pull` | тянешь траву | `player/footsteps/grass1..4` (шелест) |
| `snd_pluck` | трава сорвана | `player/footsteps/grass1..4`, играет набором |
| `snd_hold_wood` | заряд E на ящике | `wood_box_impact_hard2` |
| `snd_grow` | трава выросла заново | `ambient/materials/bump1` |
| `snd_heartbeat` | сердце при плохом здоровье | `player/heartbeat1` |
| `snd_groan_a` | стон в темноте | `town_moan1` |
| `snd_groan_b` | стон, второй | `town_muffled_cry1` |
| `snd_drip` | капля | `ambient/water/distant_drip1` |
| `snd_hurt` | смерть игрока | `player/pain1` |

Полная таблица с приоритетами — `src/t_sndmap.c`. Пути в ней записаны без
`sound/` в начале: это корень набора, а не часть пути.

Если файла нет ни одного — играет встроенный синтез движка, а не тишина.

## Проверка

После запуска в логе:

```
звуки набора «gl2»: 1234 файлов
карта звуков: 3 своих правил из assets/audio/custom/roles.txt
```

`make assets` проверяет: у каждой роли из кода есть правило в таблице, и
хотя бы один файл роли существует. Если роль молчит — он скажет заранее.
