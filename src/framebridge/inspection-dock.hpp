#pragma once
#include <obs-frontend-api.h>
#include <QJsonObject>
#include <functional>
#include "soma/visual-authoring.hpp"
class QWidget;
QWidget *soma_visual_create();
void soma_visual_register_procedures();
void soma_visual_event(obs_frontend_event event);
void soma_visual_stop();
void soma_visual_destroy();

QJsonObject soma_visual_observation();
soma::VisualAuthoring soma_visual_authoring_snapshot();
void soma_visual_set_changed(std::function<void()> callback);
